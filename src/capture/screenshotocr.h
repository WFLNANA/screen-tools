#pragma once

#include <QDialog>
#include <QImage>
#include <QProcess>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

class ScreenshotOcrDialog final : public QDialog
{
  public:
    explicit ScreenshotOcrDialog(QImage image, QWidget *owner = nullptr);
    ~ScreenshotOcrDialog() override;

  private:
    void recognize(QImage image);
    void showError(const QString &message);

    QProcess process;
    QWidget *activity;
    QLabel *status;
    QLabel *detail;
    QLabel *feedback;
    QStackedWidget *resultPages;
    QPlainTextEdit *text;
    QPushButton *copy;
};
