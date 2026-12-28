// SPDX-License-Identifier: GPL-3.0-only
#include "updatedialog.h"
#include "updateclient.h"
#include "media.h"
#include "ui.h"
#ifdef Q_OS_MACOS
#include "macupdate.h"
#elif defined(Q_OS_WIN)
#include "winupdate.h"
#include "fluent.h"
#endif

namespace oe {
namespace {
#ifdef Q_OS_WIN
// The running installer owns its .exe until it exits. Never recursively
// remove a directory, or accept a stored absolute path for cleanup.
void cleanInstaller(QSettings &settings){
    const auto name=settings.value("installer").toString();
    static const QRegularExpression valid(R"(\Aorange-update-[A-Za-z0-9]{6}/Orange-Encoder-[0-9]+\.[0-9]+\.[0-9]+-windows-x64-setup\.exe\z)");
    if(!valid.match(name).hasMatch())return;
    const QFileInfo setup(QDir::temp().filePath(name));
    const auto folder=setup.absolutePath();
    if(setup.exists()&&(QFileInfo(folder).isSymLink()||setup.isSymLink()||
        setup.canonicalPath()!=QFileInfo(QDir::tempPath()).canonicalFilePath()+"/"+name.section('/',0,0)
        ||!QFile::remove(setup.absoluteFilePath())))return;
    QDir().rmdir(folder);
    settings.remove("installer");
}
#endif

class UpdateDialog final : public QDialog {
public:
    UpdateDialog(QWidget *parent,QPushButton *control,std::function<bool()> inUse,QNetworkAccessManager *manager)
        :QDialog(parent),indicator(control),busy(std::move(inUse)),client(this,manager){
        setWindowTitle("软件更新");
        setObjectName("updates");
        setAttribute(Qt::WA_QuitOnClose,false);
#ifdef Q_OS_WIN
        setFixedWidth(456);
        fluent::styleWindow(this);
        auto *outer=new QVBoxLayout(this);
        outer->setContentsMargins(0,0,0,0);outer->setSpacing(0);
        auto *body=new QVBoxLayout;
        outer->addLayout(body);
#else
        setFixedWidth(440);
        auto *body=new QVBoxLayout(this);
#endif
        body->setContentsMargins(24,24,24,20);
        body->setSpacing(14);
        auto *top=new QHBoxLayout;
#ifdef Q_OS_WIN
        auto *icon=text("");icon->setPixmap(brandIcon().pixmap(QSize(40,40),devicePixelRatioF()));
        top->setSpacing(12);top->addWidget(icon);
#else
        auto *icon=text("");icon->setPixmap(brandIcon().pixmap(48));
        top->addWidget(icon);top->addSpacing(6);
#endif
        auto *labels=new QVBoxLayout;
        labels->addWidget(title=text("软件更新","heading"));
        QString edition;
#ifdef Q_OS_MACOS
        edition="macOS · Apple 芯片";
#elif defined(Q_OS_WIN)
        cleanInstaller(settings);
        package=isWindowsInstallation()?UpdatePackage::WindowsSetup:UpdatePackage::WindowsPortable;
        edition=package==UpdatePackage::WindowsSetup?"Windows · 安装版":"Windows · 便携版";
#endif
        labels->addWidget(text("当前版本  " OE_VERSION "    /    "+edition,"muted"));
        top->addLayout(labels,1);
        body->addLayout(top);
        body->addWidget(detail=text("","help"));
        detail->setWordWrap(true);
        detail->setMinimumHeight(44);
        body->addWidget(bar=new QProgressBar);
        bar->setTextVisible(false);
        bar->setFixedHeight(5);
        bar->hide();
        body->addWidget(rule());
        auto *limits=new QHBoxLayout;
        auto *caption=text("下载并发上限");
        connections=combo();
        connections->setObjectName("downloadConnections");
        connections->setFixedWidth(138);
        connections->setAccessibleName(caption->text());
        caption->setBuddy(connections);
        const QString hint="实际并发数取决于文件大小和服务器支持。网络不稳定时可选择单路下载。";
        connections->setToolTip(hint);
        connections->setAccessibleDescription(hint);
        connections->addItem("单路下载",1);
        connections->addItem("4 路",4);
        connections->addItem("8 路（默认）",8);
        connections->addItem("16 路",16);
        connections->addItem("32 路",32);
        const int saved=connections->findData(settings.value("downloadConnections",8).toString().toInt());
        connections->setCurrentIndex(saved>=0?saved:connections->findData(8));
        connect(connections,&QComboBox::currentIndexChanged,this,[this](int index){
            if(index>=0)settings.setValue("downloadConnections",connections->currentData());
        });
        limits->addWidget(caption);
        limits->addStretch();
        limits->addWidget(connections);
        body->addLayout(limits);
        auto *automatic=new QCheckBox("启动时自动检查更新");
        automatic->setChecked(settings.value("automatic",false).toBool());
        auto *description=text("每天最多自动查询一次 GitHub。下载和安装都需你确认。","muted");
#ifdef Q_OS_WIN
        auto *preference=new QVBoxLayout;
        preference->setSpacing(4);
        preference->addWidget(automatic);
        description->setContentsMargins(26,0,0,0);description->setWordWrap(true);
        preference->addWidget(description);
        body->addLayout(preference);
        auto *footer=new QFrame;
        footer->setObjectName("updateActions");
        outer->addWidget(footer);
        auto *row=new QHBoxLayout(footer);
        row->setContentsMargins(20,14,20,14);row->setSpacing(8);
#else
        body->addWidget(automatic);
        body->addWidget(description);
        auto *row=new QHBoxLayout;
        body->addLayout(row);
#endif
        auto *page=button("发布说明","link");
        refresh=button("重新检查","small");
        auto *later=button("关闭","plain");
        primary=button("检查更新","primary");
        row->addWidget(page);row->addWidget(refresh);row->addStretch();row->addWidget(later);row->addWidget(primary);
        connect(page,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(release.page());});
        connect(refresh,&QPushButton::clicked,this,&UpdateDialog::check);
        connect(later,&QPushButton::clicked,this,&QWidget::hide);
        connect(primary,&QPushButton::clicked,this,[this]{act();});
        connect(automatic,&QCheckBox::toggled,this,[this](bool on){settings.setValue("automatic",on);});
        connect(indicator,&QPushButton::clicked,this,[this]{
            if(state==Idle)check();
            show();raise();activateWindow();
        });
        connect(&client,&UpdateClient::checked,this,[this](const Release &result){
            release=result;
            if(release.version.isEmpty()){
                display(Idle,"已是最新版本","此设备当前没有可用的新版。","重新检查");
            }else if(!release.downloadable()){
                display(Idle,"发现新版本 "+release.version,"尚无可验证的更新包，请稍后重试或查看发布说明。","重新检查");
            }else available();
        });
        connect(&client,&UpdateClient::failed,this,[this](const QString &message){
            temp.reset();
            display(Idle,state==Checking?"检查失败":"下载失败",message,"重试");
        });
        // Count the whole transfer, not the latest individual range. Sampling
        // on a timer also clears a stale speed when the network stalls.
        connect(&speedTimer,&QTimer::timeout,this,[this]{
            if(state!=Downloading)return;
            const auto elapsed=sampleClock.restart();
            if(elapsed<=0)return;
            const auto rate=qMax<qint64>(0,received-sampled)*1000/elapsed;
            sampled=received;
            showTransfer(sizeLabel(rate)+"/s");
        });
        connect(&client,&UpdateClient::transferMode,this,[this](int count){
            if(state!=Downloading)return;
            mode=count>1?QString("最多 %1 路并行").arg(count):QString("单路下载");
            received=sampled=0;
            bar->setRange(0,int(release.size));
            sampleClock.start();
            speedTimer.start(500);
            showTransfer("测速中…");
        });
        connect(&client,&UpdateClient::progress,this,[this](qint64 bytes){
            if(state==Downloading)received=bytes;
        });
        connect(&client,&UpdateClient::downloaded,this,&UpdateDialog::prepare);
        auto *startup=new QTimer(this);
        startup->setObjectName("startupUpdate");
        startup->setSingleShot(true);
        connect(startup,&QTimer::timeout,this,[this]{
            const auto now=QDateTime::currentSecsSinceEpoch();
            const auto last=settings.value("lastCheck",0).toLongLong();
            if(state==Idle&&!isVisible()&&settings.value("automatic",false).toBool()&&(last>now||last<=now-86400))
                check();
        });
        startup->start(2500);
    }

    ~UpdateDialog() override {
        client.cancel();
        if(worker){
            worker->requestInterruption();
            worker->wait();
        }
    }
private:
    enum State { Idle,Checking,Available,Downloading,Preparing,Ready,Save };
    void showTransfer(const QString &speed){
        bar->setValue(int(received));
        detail->setText(sizeLabel(received)+"  /  "+sizeLabel(release.size)+"    ·    "+speed+
                        "\n"+mode+"    ·    关闭窗口后仍会继续下载。");
    }
    void display(State next,const QString &heading,const QString &message,const QString &action){
        speedTimer.stop();
        state=next;
        title->setText(heading);
        detail->setText(message);
        bar->setVisible(next==Downloading||next==Preparing);
        bar->setRange(0,0);
        primary->setText(action);
        primary->setEnabled(next!=Preparing);
        connections->setEnabled(next!=Downloading&&next!=Preparing);
        refresh->setVisible(next==Available||next==Ready||next==Save);
        QString label="检查更新";
        if(next==Available)label="更新至 "+release.version;
        if(next==Downloading)label="正在下载";
        if(next==Preparing)label="正在校验";
        if(next==Ready||next==Save)label="更新已就绪";
        indicator->setText(label);
        indicator->setObjectName(next>=Available?"link":"ghost");
        setGlyph(indicator,"update");
        indicator->style()->unpolish(indicator);
        indicator->style()->polish(indicator);
        adjustSize();
    }
    void check(){
        stage.reset();temp.reset();
        release={};
        settings.setValue("lastCheck",QDateTime::currentSecsSinceEpoch());
        display(Checking,"正在检查更新…","正在查询适用于此设备的正式版本。","取消");
        client.check(package,OE_VERSION);
    }
    void available(){
        QString target;
        if(package==UpdatePackage::WindowsSetup)target="安装版会覆盖原目录，无需卸载。";
        if(package==UpdatePackage::WindowsPortable)target="便携版将下载 ZIP，不会改动原目录。";
        display(Available,"发现新版本 "+release.version,"下载大小约 "+sizeLabel(release.size)+
            "。"+target+"软件会核对发布签名和文件完整性，下载期间可以继续转码。","下载更新");
    }
    void act(){
        switch(state){
        case Idle:check();break;
        case Checking:
            client.cancel();
            display(Idle,"已取消检查","可以随时重新检查更新。","重新检查");
            break;
        case Available:
            temp=std::make_unique<QTemporaryDir>(QDir::tempPath()+"/orange-update-XXXXXX");
            if(!temp->isValid()){detail->setText("无法创建下载目录，请检查磁盘空间和权限。");break;}
            path=temp->filePath(release.fileName);
            display(Downloading,"正在下载 "+release.version,"正在验证发布签名…","取消下载");
            client.setMaxConnections(connections->currentData().toInt());
            client.download(release,path);
            break;
        case Downloading:
            client.cancel();temp.reset();available();break;
        case Preparing:break;
        case Ready:install();break;
        case Save:save();break;
        }
    }
    QString mark(const QString &file) const {
#ifdef Q_OS_MACOS
        return markMacDownload(file);
#elif defined(Q_OS_WIN)
        return markWindowsDownload(file,release.downloadUrl());
#else
        Q_UNUSED(file);
        return "当前平台不支持安装。";
#endif
    }
    void prepare(){
        display(Preparing,"正在校验 "+release.version,"校验完成后即可安装。","请稍候");
        const auto error=mark(path);
        if(!error.isEmpty()){
            temp.reset();
            display(Idle,"无法保存更新",error,"重新检查");
            return;
        }
#ifdef Q_OS_MACOS
        const auto pattern=macUpdateStageTemplate();
        if(!pattern.isEmpty())stage=std::make_unique<QTemporaryDir>(pattern);
        if(!stage||!stage->isValid()){
            manual("当前位置无法直接更新。保存 DMG，退出后拖入「应用程序」并选择替换。");
            return;
        }
        worker=QThread::create([this]{
            const auto result=stageMacUpdate(path,release.version,*stage);
            QMetaObject::invokeMethod(this,[this,result]{
                if(!result.isEmpty()){
                    stage.reset();temp.reset();
                    display(Idle,"无法准备更新",result,"重新检查");
                }else display(Ready,"已就绪  "+release.version,"重启将清空当前队列，已导出的文件会保留。macOS 可能要求确认打开新版。","安装并重启");
            },Qt::QueuedConnection);
        });
        worker->setParent(this);
        connect(worker,&QThread::finished,worker,&QObject::deleteLater);
        worker->start();
#elif defined(Q_OS_WIN)
        if(package==UpdatePackage::WindowsPortable)
            manual("便携版已通过校验。保存 ZIP 后请完整解压到新目录，原目录不会改动。");
        else display(Ready,"已就绪  "+release.version,"退出后将更新原安装目录，当前队列会清空。安装完成后可重新启动。","退出并更新");
#endif
    }
    void manual(const QString &message){
        display(Save,"手动安装 "+release.version,message,package==UpdatePackage::Mac?"保存 DMG":"保存 ZIP");
    }
    void save(){
        const auto folder=QFileDialog::getExistingDirectory(this,"保存更新包到",
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        if(folder.isEmpty())return;
        const auto target=QDir(folder).filePath(release.fileName);
        if(!QFile::copy(path,target)){
            detail->setText("保存失败，请确认目录可写且没有同名文件。");return;
        }
        const auto error=mark(target);
        QFile saved(target);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!error.isEmpty()||!saved.open(QIODevice::ReadOnly)||!hash.addData(&saved)||hash.result()!=release.sha256){
            saved.close();
            QFile::remove(target);
            detail->setText(error.isEmpty()?"保存后校验失败，请重试。":error);return;
        }
        display(Idle,"已保存 "+release.version,package==UpdatePackage::WindowsPortable?
            "请将 ZIP 完整解压到新目录，再运行其中的 OrangeEncoder.exe。":
            "退出后打开下载的文件即可更新。","重新检查");
        temp.reset();
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    }
    void install(){
        if(busy()){
            detail->setText("正在导入或转码，请等任务结束后再安装。重启会清空当前队列。");return;
        }
#ifdef Q_OS_MACOS
        const auto error=installMacUpdate(*stage);
        if(!error.isEmpty()){manual(error);return;}
#elif defined(Q_OS_WIN)
        // The system confirmation can run a nested event loop.
        setEnabled(false);
        parentWidget()->setEnabled(false);
        const auto error=installWindowsUpdate(path,release.sha256);
        parentWidget()->setEnabled(true);
        setEnabled(true);
        if(!error.isEmpty()){detail->setText(error);return;}
        temp->setAutoRemove(false);
        settings.setValue("installer",QFileInfo(temp->path()).fileName()+"/"+release.fileName);
#endif
        qApp->quit();
    }
    QPushButton *indicator,*primary,*refresh;
    QComboBox *connections;
    QLabel *title,*detail;
    QProgressBar *bar;
    QTimer speedTimer;
    QElapsedTimer sampleClock;
    qint64 received=0,sampled=0;
    QString mode;
    std::function<bool()> busy;
    QSettings settings{QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Updates"};
    State state=Idle;
    UpdatePackage package=UpdatePackage::Mac;
    UpdateClient client;
    Release release;
    std::unique_ptr<QTemporaryDir> temp,stage;
    QString path;
    QPointer<QThread> worker;
};
}
QPushButton *updateControl(QWidget *parent,std::function<bool()> busy,QNetworkAccessManager *manager){
    auto *control=button("检查更新","ghost","update",parent);
    new UpdateDialog(parent,control,std::move(busy),manager);
    return control;
}
} // namespace oe
