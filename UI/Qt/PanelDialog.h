#pragma once

#include <UI/Qt/TabOutline.h>

#include <QColor>
#include <QString>

#include <functional>

class QWidget;

namespace Ladybird {

struct PanelLook {
    QString name;
    QString icon;
    // Invalid if the panel has the color of the text.
    QColor color;
};

enum class PanelDialogFocus : quint8 {
    Name,
    Icon,
};

// Asks for the name, the color and the icon of a panel, starting from those it has. Calls `on_accept` unless the user
// cancels.
void ask_for_panel(QWidget& parent, QString const& title, QString const& accept_text, TabOutline::Panel const&, PanelDialogFocus, std::function<void(PanelLook const&)> on_accept);

// Asks for the name of a group. Calls `on_accept` unless the user cancels.
void ask_for_group_name(QWidget& parent, QString const& title, QString const& accept_text, QString const& name, std::function<void(QString const&)> on_accept);

}
