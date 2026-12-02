#pragma once
#include <QtWidgets>
#include <functional>

class NetworkPage final : public QScrollArea
{
  public:
    explicit NetworkPage(QWidget *parent = nullptr);
    ~NetworkPage() override;

  protected:
    void showEvent(QShowEvent *event) override;

  private:
    QComboBox *interfaces;
    QLabel *repairStatus, *dnsStatus;
    QHash<QString, QLabel *> checkValues;
    QTableWidget *ranking;
    bool rankingComplete = false;
    QPushButton *diagnose, *rank, *apply, *restore, *renew, *flush, *refresh;
    QProcess *job = nullptr;
    bool changeInProgress = false;
    QJsonObject adapter() const;
    void loadAdapters();
    void syncActions();
    void diagnoseAdapter();
    void rankDns();
    QStringList candidateServers() const;
    void displayRanking(const QList<QJsonObject> &rows);
    QString selectedServer() const;
    void change(QString op);
    void stopJob();
    void run(QString program, QStringList arguments, int timeout, std::function<void(QByteArray)> output,
             std::function<void(int, QString)> done);
    void probe(QJsonObject request, std::function<void(QJsonObject)> output, std::function<void(int, QString)> done);
};
