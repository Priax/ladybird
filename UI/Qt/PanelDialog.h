#pragma once

#include <UI/Qt/TabOutline.h>

#include <QColor>
#include <QString>

#include <optional>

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

// Asks for the name, the color and the icon of a panel, starting from those it has. Returns nothing if the user cancels.
std::optional<PanelLook> ask_for_panel(QWidget& parent, QString const& title, TabOutline::Panel const& = {}, PanelDialogFocus = PanelDialogFocus::Name);

}
