/*
 * N2Views — custom tab views for node applications that speak Node 2.0.
 *
 * Author : Sylvain Deguire (VA2OPS)
 *
 * A LiaisonOS node app signs its banner "[LiaisonOS:<APP>-<ver>:N2]". Node 2.0
 * answers with its own signature; the app then drops its menus and talks in
 * one-line commands and "@<APP>|kind|field|..." data lines, each reply closed
 * by "@<APP>|END". A view turns those lines into a real UI; the raw text stays
 * one click away (the tab's "Raw" box).
 */
#pragma once

#include <QWidget>
#include <QStringList>

class QComboBox;
class QPushButton;
class QTextBrowser;
class QLabel;

class N2AppView : public QWidget
{
    Q_OBJECT
public:
    explicit N2AppView(QWidget *parent = nullptr) : QWidget(parent) {}
    // One data line from the app, split on '|' without the "@APP|" prefix.
    virtual void dataLine(const QStringList &f) = 0;
    // Live = in the app, handshake done: commands may be sent.
    virtual void setLive(bool on) = 0;
    // Where to keep per-node data (QSettings group, e.g. "Node2/VA2OPS-7/WX").
    virtual void setStore(const QString &group) = 0;
    // The app's options/buttons, placed by Node 2.0 on the tab's top row
    // (next to Connect), so they stay visible in Raw too.
    virtual QWidget *controls() = 0;
signals:
    void sendLine(const QString &line);
};

// The view for an app id, or nullptr when the app has none (plain terminal).
N2AppView *makeN2View(const QString &app, QWidget *parent = nullptr);

// --- WX ---------------------------------------------------------------------

class WxView : public N2AppView
{
    Q_OBJECT
public:
    explicit WxView(QWidget *parent = nullptr);
    void dataLine(const QStringList &f) override;
    void setLive(bool on) override;
    void setStore(const QString &group) override;
    QWidget *controls() override { return m_controls; }

private:
    void fillRegions(const QString &spec);
    void fillCities(const QString &abbr, const QStringList &cities);
    void onRegionChanged();
    void get();
    void render();
    void remember();
    void updateState();

    QWidget      *m_controls;
    QComboBox    *m_lang;
    QComboBox    *m_mode;
    QComboBox    *m_region;
    QComboBox    *m_city;
    QPushButton  *m_get;
    QTextBrowser *m_out;
    QLabel       *m_status;

    QString       m_store;
    bool          m_live = false;
    bool          m_busy = false;
    bool          m_filling = false;
    QString       m_pendingCities;      // abbr asked with CITIES, no answer yet
    // the reply being received
    bool          m_inResult = false;
    QString       m_kind, m_cityName, m_source;
    QList<QStringList> m_rows;
};
