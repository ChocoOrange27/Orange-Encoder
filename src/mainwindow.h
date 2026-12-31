// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runner.h"
#include "settingspanel.h"

namespace oe {
#ifdef Q_OS_WIN
namespace fluent {class VersionRow;}
#endif
enum class State { Pending, Queued, Running, Done, Failed, Canceled };
struct Version {
    int id = 0;
    Options options;
    bool linked = true;
    State state = State::Pending;
    QString status, path, details, targetDir;
    int percent = 0;
};
struct Clip {
    Media media;
    VideoSamples samples;
    QPixmap poster;
    QList<Version> versions;
};
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
    void addPaths(const QStringList &paths);
protected:
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray &type,void *message,qintptr *result) override;
    void resizeEvent(QResizeEvent *event) override;
#endif
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    void setup();
    bool canImport() const;
    bool editable(const Version &v) const;
    bool pendingOnly() const;
    void chooseFiles();
    void readNext();
    void probeEnded(bool success);
    void rebuild();
    void updateSummary();
    void updateEstimates();
    void applyBatch(const Options &o);
    Clip *previewClip();
    void selectPanel(int id);
    void setOptions(int id,const Options &o,bool linked);
    void addVersion(int clip);
    void removeClip(int clip);
    void reset();
    void chooseFolder();
    void reveal(const QString &path);
    void enqueue(int onlyId=0);
    void startNext();
    void startOutput(int id);
    void updateProgress();
    void cancelQueue();
    void finishRun();
    void notify(const QString &msg, bool warning=false);
    void showDetails(int id);
    void showStatus(int id);
    void renderStatus(const Version &v);
    QString outputDir(const Clip &c) const;
    Clip *owner(int id);
    Version *version(int id);
    QWidget *clipCard(int i);
    QWidget *versionLine(int i,int j);
    QList<Clip> clips;
    Options batch;
    QHash<int,Runner*> active;
    int parallelLimit=1;
    QProcess probe;
    QTimer probeTimeout;
    enum class ImportStage { Metadata, Timeline, Poster } importStage = ImportStage::Metadata;
    TransportScan scan;
    QQueue<QString> inputs;
    QString probing, lastFolder;
    std::optional<Media> importing;
    QStringList badFiles, deferredImports;
    int serial=0, selected=0, total=0, finished=0, failed=0;
    bool encoding=false, stopping=false, closing=false;
    QQueue<int> queue;
    SettingsPanel *panel=nullptr;
    QScrollArea *scroll;
    QStackedWidget *stage;
    QWidget *rows,*fileTools;
    void highlightDrop(bool active);
    QVBoxLayout *list;
    QPushButton *choose,*clear,*go,*folder,*folderReset;
    QLabel *summary,*notice,*destination,*numFiles;
    QProgressBar *progress;
    QHash<int,QLabel*> messages;
    QHash<int,QPushButton*> actions;
    QHash<int,QComboBox*> formats;
#ifdef Q_OS_WIN
    QPushButton *addFolder,*stopAll;
    QComboBox *parallel;
    QWidget *notification;
    QHash<int,fluent::VersionRow*> versionRows;
    bool hasResults=false;
#endif
#ifdef Q_OS_MACOS
    QAction *openFilesAction,*openFolderAction;
#endif
};

// macOS can deliver a group of Finder open events before the window is ready.
class EncoderApplication final : public QApplication {
public:
    using QApplication::QApplication;
    void attach(MainWindow &window);
protected:
    bool event(QEvent *event) override;
private:
    QPointer<MainWindow> mainWindow;
    QStringList pending;
};
} // namespace oe
