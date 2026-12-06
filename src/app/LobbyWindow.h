#pragma once

#include <QPointer>
#include <QWidget>

#include "app/GameWindow.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QMediaPlayer;
class QPushButton;
class QSlider;
class QSpinBox;

namespace lt {

class LobbyWindow : public QWidget {
public:
    LobbyWindow();

private:
    MapData selectedMap() const;
    QString playerName() const;
    void doSolo();
    void doHost();
    void doJoin();
    void openGame(GameWindow *game);
    void setStatus(const QString &text, bool error = false);

    QPointer<GameWindow> active_;
    QComboBox *map_ = nullptr;
    QComboBox *difficulty_ = nullptr;
    QSpinBox *bots_ = nullptr;
    QLineEdit *address_ = nullptr;
    QLineEdit *nickname_ = nullptr;
    QCheckBox *shake_ = nullptr;
    QSlider *volume_ = nullptr;
    QLabel *status_ = nullptr;
    QPushButton *copy_ = nullptr;
    QMediaPlayer *musicPlayer_ = nullptr;
};

} // namespace lt
