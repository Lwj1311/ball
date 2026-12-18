#pragma once

#include <QMenu>

// Tray / popup menu drawn in the same comic style as the floating ball:
// warm cream panel, thick ink outline, rounded pastel hover pills and a
// green status dot for checkable entries. Layout colours live in the
// stylesheet; paintEvent adds the panel artwork and little sparkles.
class ComicMenu : public QMenu
{
public:
    explicit ComicMenu(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};