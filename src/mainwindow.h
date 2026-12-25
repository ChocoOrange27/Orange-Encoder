// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runner.h"
#include "settingspanel.h"

namespace oe {
enum class State { Pending, Running, Done, Failed, Canceled };
struct Version {
    int id = 0;
    Options options;
    bool linked = true;
    State state = State::Pending;
    QString status, path, details;
};
struct Clip {
    Media media;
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
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    void setup();
    void chooseFiles();
    void readNext();
    void probeEnded(bool success);
    void rebuild();
    void updateSummary();
    void updatePreset();
    void applyBatch(const Options &o);
    void setBatchMode();
    void selectPanel(int id);
    void setOptions(int id,const Options &o,bool linked);
    void addVersion(int clip);
    void removeClip(int clip);
    void reset();
    void chooseFolder();
    void reveal(const QString &path);
    void enqueue(int onlyId=0);
    void startNext();
    void cancelQueue();
    void finishRun();
    void notify(const QString &msg, bool warning=false);
    void showDetails(int id);
    void showStatus(int id);
    QString outputDir(const Clip &c) const;
    Clip *owner(int id);
    Version *version(int id);
    QWidget *clipCard(int i);
    QWidget *versionLine(int i,int j);
    QList<Clip> clips;
    Options batch;
    Runner worker;
    QProcess probe;
    QTimer probeTimeout;
    QQueue<QString> inputs;
    QString probing, lastFolder;
    std::optional<Media> importing;
    QStringList badFiles;
    int serial=0, selected=-1, runningId=0, total=0, finished=0, failed=0;
    bool encoding=false, stopping=false, closing=false;
    QQueue<int> queue;
    SettingsPanel *panel;
    QScrollArea *scroll;
    QStackedWidget *stage;
    QWidget *rows,*controls,*fileTools;
    QVBoxLayout *list;
    QPushButton *choose,*clear,*batchSettings,*go,*folder,*folderReset;
    QLabel *summary,*notice,*destination,*numFiles;
    QComboBox *batchPreset,*batchMode;
    QDoubleSpinBox *batchSize;
    QProgressBar *progress;
    QHash<int,QLabel*> messages;
    QHash<int,QPushButton*> actions;
};
} // namespace oe
