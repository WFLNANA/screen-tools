#pragma once
#include <QtWidgets>
#include <functional>

class NetworkPage final : public QScrollArea
{
  public:
    explicit NetworkPage(QWidget *parent = nullptr);
    ~NetworkPage() override;

  private:
    QStackedWidget *pages;
    QComboBox *interfaces, *choices;
    QLabel *speedStatus, *download, *upload, *repairStatus, *dnsStatus, *ranking;
    QLabel *diagnostics;
    QPushButton *speedButton, *diagnose, *rank, *apply, *restore, *renew, *flush, *refresh;
    QWidget *adapterBar;
    QProcess *job = nullptr;
    bool changeInProgress = false;
    QJsonObject adapter() const;
    void loadAdapters();
    void syncActions();
    void startSpeed();
    void speedPhase(int phase, int bytes);
    void diagnoseAdapter();
    void rankDns();
    void change(QString op);
    void stopJob();
    void run(QString program, QStringList arguments, int timeout, QByteArray input,
             std::function<void(QByteArray)> output, std::function<void(int, QString)> done);
    void probe(QJsonObject request, std::function<void(QJsonObject)> output,
               std::function<void(int, QString)> done);
};
