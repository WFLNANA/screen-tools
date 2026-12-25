#pragma once

#include "panelstyle.h"

namespace PanelStyle
{
class StepBox : public QSpinBox
{
  public:
    StepBox()
    {
        setProperty("deskStepper", true);
    }

  protected:
    void paintEvent(QPaintEvent *event) override
    {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox option;
        initStyleOption(&option);
        const auto &theme = PanelStyle::tokens();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto chevron = [&](QStyle::SubControl control, StepEnabledFlag step, qreal direction) {
            const QRect button = style()->subControlRect(QStyle::CC_SpinBox, &option, control, this);
            const QPointF center = QRectF(button).center();
            const auto ink = isEnabled() && option.stepEnabled.testFlag(step) ? theme.iconInk : theme.controlDisabledInk;
            painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygonF{center + QPointF(-3, direction * 1.5),
                                           center + QPointF(0, -direction * 1.5),
                                           center + QPointF(3, direction * 1.5)});
        };
        chevron(QStyle::SC_SpinBoxUp, StepUpEnabled, 1);
        chevron(QStyle::SC_SpinBoxDown, StepDownEnabled, -1);
    }
};
} // namespace PanelStyle
