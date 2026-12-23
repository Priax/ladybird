#pragma once

#include <UI/Qt/TabOutline.h>

#include <optional>

class QWidget;

namespace Ladybird {

struct PanelLook {
    QString name;
    QString icon;
};

enum class PanelDialogFocus : quint8 {
    Name,
    Icon,
};

// Asks for the name and the icon of a panel, starting from those it has. Returns nothing if the user cancels.
std::optional<PanelLook> ask_for_panel(QWidget& parent, QString const& title, TabOutline::Panel const& = {}, PanelDialogFocus = PanelDialogFocus::Name);

}
