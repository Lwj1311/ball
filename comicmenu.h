#pragma once

#include <QMenu>

// Tray / popup menu drawn in the same comic style as the floating ball:
// warm cream panel, thick ink outline, rounded pastel hover pills and a
// green status dot for checkable entries. Layout colours live in the
// stylesheet; paintEvent adds the panel artwork and little sparkles.
class ComicMenu : public QMenu
{
public:
    // `reserveIndicator` keeps a wider left padding so the round indicator of
    // checkable entries (e.g. the outfit picker) does not overlap the text.
    // Menus without checkable entries stay compact.
    explicit ComicMenu(QWidget *parent = nullptr, bool reserveIndicator = false);

protected:
    void paintEvent(QPaintEvent *event) override;
};