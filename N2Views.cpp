/*
 * N2Views — custom tab views for Node 2.0 node applications. See N2Views.h.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */
#include "N2Views.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QPushButton>
#include <QTextBrowser>
#include <QLabel>
#include <QSettings>
#include <QStandardItemModel>

QString GetConfPath();

N2AppView *makeN2View(const QString &app, QWidget *parent)
{
    if (app.compare("WX", Qt::CaseInsensitive) == 0)
        return new WxView(parent);
    return nullptr;
}

// --- WX ---------------------------------------------------------------------

WxView::WxView(QWidget *parent)
    : N2AppView(parent)
{
    QVBoxLayout *main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);

    m_controls = new QWidget(this);
    QHBoxLayout *bar = new QHBoxLayout(m_controls);
    bar->setContentsMargins(0, 0, 0, 0);
    m_lang = new QComboBox();
    m_lang->addItem("EN", "E");
    m_lang->addItem("FR", "F");
    m_lang->setToolTip("Language of Environment Canada forecasts (NWS is English only).");
    bar->addWidget(m_lang);
    m_mode = new QComboBox();
    m_mode->addItem("Forecast", "N");
    m_mode->addItem("Alerts", "A");
    bar->addWidget(m_mode);
    bar->addSpacing(8);
    bar->addWidget(new QLabel("Prov"));
    m_region = new QComboBox();
    m_region->setMinimumContentsLength(4);
    bar->addWidget(m_region);
    bar->addWidget(new QLabel("City"));
    m_city = new QComboBox();
    m_city->setMinimumContentsLength(8);
    m_city->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    bar->addWidget(m_city, 1);
    m_get = new QPushButton("Get");
    m_get->setDefault(true);
    bar->addWidget(m_get);

    m_out = new QTextBrowser();
    m_out->setOpenLinks(false);
    m_out->setPlaceholderText("Press Connect, pick a province/state and a city, then Get.");
    main->addWidget(m_out, 1);

    m_status = new QLabel();
    main->addWidget(m_status);

    connect(m_region, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { if (!m_filling) onRegionChanged(); });
    connect(m_get, &QPushButton::clicked, this, &WxView::get);
    connect(m_lang, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { remember(); });
    connect(m_mode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { remember(); });
    connect(m_city, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { if (!m_filling) remember(); });
    updateState();
}

void WxView::setStore(const QString &group)
{
    if (group == m_store) return;
    m_store = group;
    QSettings s(GetConfPath(), QSettings::IniFormat);
    m_filling = true;
    const int li = m_lang->findData(s.value(m_store + "/lang", "E"));
    if (li >= 0) m_lang->setCurrentIndex(li);
    const int mi = m_mode->findData(s.value(m_store + "/mode", "N"));
    if (mi >= 0) m_mode->setCurrentIndex(mi);
    m_filling = false;
    const QString regions = s.value(m_store + "/regions").toString();
    if (!regions.isEmpty()) fillRegions(regions);       // known from a past visit
}

void WxView::remember()
{
    if (m_store.isEmpty() || m_filling) return;
    QSettings s(GetConfPath(), QSettings::IniFormat);
    s.setValue(m_store + "/lang", m_lang->currentData());
    s.setValue(m_store + "/mode", m_mode->currentData());
    if (!m_region->currentData().toString().isEmpty())
        s.setValue(m_store + "/region", m_region->currentData());
    if (m_city->currentIndex() >= 0)
        s.setValue(m_store + "/city", m_city->currentText());
}

void WxView::setLive(bool on)
{
    m_live = on;
    if (!on) { m_busy = false; m_pendingCities.clear(); }
    if (on && m_city->count() == 0) onRegionChanged();   // ask for the cities now
    updateState();
}

void WxView::updateState()
{
    m_get->setEnabled(m_live && !m_busy && m_city->count() > 0);
    if (!m_live)
        m_status->setText("Not in WX — press Connect on this tab.");
    else if (m_busy)
        m_status->setText("Waiting for WX…");
    else
        m_status->clear();
}

void WxView::fillRegions(const QString &spec)
{
    // "CANADA:QC,ON,...;USA:NY,..."
    QSettings s(GetConfPath(), QSettings::IniFormat);
    const QString want = m_region->currentData().toString().isEmpty()
        ? s.value(m_store + "/region").toString() : m_region->currentData().toString();
    m_filling = true;
    m_region->clear();
    for (const QString &group : spec.split(';', Qt::SkipEmptyParts)) {
        const QString name = group.section(':', 0, 0);
        if (m_region->count() > 0) m_region->insertSeparator(m_region->count());
        m_region->addItem(QString("— %1 —").arg(name));
        if (auto *model = qobject_cast<QStandardItemModel *>(m_region->model()))
            model->item(m_region->count() - 1)->setEnabled(false);   // a heading
        for (const QString &abbr : group.section(':', 1).split(',', Qt::SkipEmptyParts))
            m_region->addItem(abbr, abbr);
    }
    int idx = want.isEmpty() ? -1 : m_region->findData(want);
    if (idx < 0) idx = m_region->findData("QC");
    if (idx < 0) for (int i = 0; i < m_region->count() && idx < 0; ++i)
        if (!m_region->itemData(i).toString().isEmpty()) idx = i;
    m_region->setCurrentIndex(idx);
    m_filling = false;
    onRegionChanged();
}

void WxView::onRegionChanged()
{
    const QString abbr = m_region->currentData().toString();
    if (abbr.isEmpty()) return;
    remember();
    QSettings s(GetConfPath(), QSettings::IniFormat);
    const QStringList cached = s.value(m_store + "/cities/" + abbr).toStringList();
    if (!cached.isEmpty()) {
        fillCities(abbr, cached);
        return;
    }
    m_filling = true;
    m_city->clear();
    m_filling = false;
    if (m_live && !m_busy) {
        m_busy = true;
        m_pendingCities = abbr;
        emit sendLine("CITIES " + abbr);
    }
    updateState();
}

void WxView::fillCities(const QString &abbr, const QStringList &cities)
{
    if (abbr != m_region->currentData().toString()) return;
    QSettings s(GetConfPath(), QSettings::IniFormat);
    const QString want = m_city->currentText().isEmpty()
        ? s.value(m_store + "/city").toString() : m_city->currentText();
    m_filling = true;
    m_city->clear();
    m_city->addItems(cities);
    const int idx = m_city->findText(want);
    m_city->setCurrentIndex(idx >= 0 ? idx : 0);
    m_filling = false;
    remember();
    updateState();
}

void WxView::get()
{
    if (!m_live || m_busy || m_city->currentIndex() < 0) return;
    m_busy = true;
    m_out->setHtml(QString("<p><i>Asking WX for %1…</i></p>").arg(m_city->currentText().toHtmlEscaped()));
    emit sendLine(QString("GET %1,%2,%3,%4")
                      .arg(m_lang->currentData().toString(), m_mode->currentData().toString(),
                           m_region->currentData().toString())
                      .arg(m_city->currentIndex() + 1));
    updateState();
}

void WxView::dataLine(const QStringList &f)
{
    const QString kind = f.value(0).toUpper();
    if (kind == "HELLO") {
        return;
    } else if (kind == "REGIONS") {
        QSettings(GetConfPath(), QSettings::IniFormat).setValue(m_store + "/regions", f.value(1));
        fillRegions(f.value(1));
    } else if (kind == "CITIES") {
        const QString abbr = f.value(1).toUpper();
        const QStringList cities = f.value(2).split(';', Qt::SkipEmptyParts);
        QSettings(GetConfPath(), QSettings::IniFormat).setValue(m_store + "/cities/" + abbr, cities);
        if (m_pendingCities == abbr) m_pendingCities.clear();
        fillCities(abbr, cities);
    } else if (kind == "BEGIN") {
        m_inResult = true;
        m_kind = f.value(1);
        m_cityName = f.value(2);
        m_source = f.value(3);
        m_rows.clear();
    } else if (kind == "END") {
        if (m_inResult) render();
        m_inResult = false;
        m_busy = false;
        updateState();
        // A region picked while busy: its cities were not asked yet.
        if (m_live && m_city->count() == 0 && m_pendingCities.isEmpty()) onRegionChanged();
    } else if (kind == "ERR" && !m_inResult) {
        m_out->setHtml(QString("<p style='color:#c62828;'><b>WX:</b> %1</p>").arg(f.value(1).toHtmlEscaped()));
    } else if (m_inResult) {
        m_rows << f;
    }
}

static QString esc(const QString &s) { return s.toHtmlEscaped(); }

static QString severityColor(const QString &a, const QString &b)
{
    const QString s = (a + " " + b).toLower();
    if (s.contains("warning") || s.contains("high") || s.contains("severe") || s.contains("extreme"))
        return "#c62828";
    if (s.contains("watch") || s.contains("moderate") || s.contains("medium"))
        return "#FFA500";
    return "#c9a400";
}

void WxView::render()
{
    const QString src = m_source == "EC" ? "Environment Canada"
                      : m_source == "NWS" ? "NOAA / National Weather Service" : m_source;
    QString h = QString("<h3 style='margin-bottom:2px;'>%1 — %2</h3>"
                        "<div style='color:gray; margin-bottom:8px;'>%3</div>")
                    .arg(esc(m_cityName), m_kind == "A" ? "Alerts" : "Forecast", esc(src));
    QString table;
    for (const QStringList &r : m_rows) {
        const QString k = r.value(0).toUpper();
        if (k == "CUR") {
            QString t = r.value(2);
            if (!t.isEmpty() && t != "N/A") t += "°C";
            h += QString("<table cellpadding='4' style='margin-bottom:8px; border:1px solid #FFA500;'><tr>"
                         "<td><b style='font-size:large;'>%1</b></td><td><b style='font-size:large;'>%2</b></td>"
                         "<td>Wind %3</td><td>Humidity %4</td><td>Pressure %5</td></tr></table>")
                     .arg(esc(r.value(1)), esc(t), esc(r.value(3)), esc(r.value(4)), esc(r.value(5)));
        } else if (k == "FC") {
            QString temps = r.value(2);
            temps.replace(" deg ", "°");
            QString extra;
            if (!r.value(3).isEmpty()) extra += "POP " + esc(r.value(3));
            if (!r.value(4).isEmpty()) extra += (extra.isEmpty() ? "" : "<br>") + esc("Wind " + r.value(4));
            table += QString("<tr><td valign='top' style='padding-right:10px;'><b>%1</b></td>"
                             "<td valign='top' style='padding-right:10px; white-space:nowrap; color:#FFA500;'><b>%2</b></td>"
                             "<td valign='top' style='padding-right:10px; white-space:nowrap;'>%3</td>"
                             "<td valign='top'>%4</td></tr>")
                         .arg(esc(r.value(1)), esc(temps), extra, esc(r.value(5)));
        } else if (k == "AL") {
            const QString c = severityColor(r.value(1), r.value(2));
            h += QString("<table width='100%' cellpadding='4' style='margin-bottom:6px;'><tr>"
                         "<td width='6' style='background:%1;'></td><td>"
                         "<b style='color:%1;'>%2</b> <span style='color:gray;'>(%3)</span><br>%4"
                         "</td></tr></table>")
                     .arg(c, esc(r.value(1).toUpper()), esc(r.value(2)), esc(r.value(3)));
        } else if (k == "NONE") {
            h += QString("<p style='color:#2e7d32;'><b>%1</b></p>").arg(esc(r.value(1)));
        } else if (k == "ERR") {
            h += QString("<p style='color:#c62828;'><b>%1</b></p>").arg(esc(r.value(1)));
        }
    }
    if (!table.isEmpty())
        h += "<table cellpadding='3' cellspacing='0' width='100%'>" + table + "</table>";
    m_out->setHtml(h);
}
