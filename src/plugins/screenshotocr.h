#pragma once

#include <QDialog>
#include <QImage>
#include <QProcess>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

inline constexpr auto screenshotOcrId = "screenshot-ocr";

class ScreenshotOcrDialog final : public QDialog
{
  public:
    explicit ScreenshotOcrDialog(QImage image, QWidget *owner = nullptr);
    ~ScreenshotOcrDialog() override;
    void recognize(const QString &program);
    void showError(const QString &message);

  private:
    QImage image;
    QProcess process;
    QWidget *activity;
    QLabel *status;
    QLabel *detail;
    QLabel *feedback;
    QStackedWidget *resultPages;
    QPlainTextEdit *text;
    QPushButton *copy;
};
