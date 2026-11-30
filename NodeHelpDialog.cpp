/*
 * NodeHelpDialog.cpp
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#include "NodeHelpDialog.h"
#include "BBSCache.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QPushButton>
#include <QFontDatabase>
#include <QDateTime>


NodeHelpDialog::NodeHelpDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("LiaisonOS — Node Commands (?)");
    setMinimumSize(640, 520);

    QVBoxLayout *main = new QVBoxLayout(this);

    QHBoxLayout *top = new QHBoxLayout();
    top->addWidget(new QLabel("Node"));
    m_nodeCombo = new QComboBox();
    m_nodeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    top->addWidget(m_nodeCombo);
    top->addStretch();
    m_updatedLabel = new QLabel();
    top->addWidget(m_updatedLabel);
    main->addLayout(top);

    // Monospace so the node's column-aligned command list lines up.
    m_view = new QPlainTextEdit();
    m_view->setReadOnly(true);
    m_view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_view->setLineWrapMode(QPlainTextEdit::NoWrap);
    main->addWidget(m_view, /*stretch=*/1);

    QHBoxLayout *btns = new QHBoxLayout();
    m_refreshBtn = new QPushButton("Refresh (send ? live)");
    m_refreshBtn->setToolTip("Re-send \"?\" over your current session (RF or Telnet) and update the cache");
    btns->addWidget(m_refreshBtn);
    btns->addStretch();
    m_closeBtn = new QPushButton("Close");
    btns->addWidget(m_closeBtn);
    main->addLayout(btns);

    connect(m_nodeCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(loadSelected()));
    connect(m_refreshBtn, &QPushButton::clicked, this, &NodeHelpDialog::onRefresh);
    connect(m_closeBtn,   &QPushButton::clicked, this, &QDialog::accept);
    if (g_bbsCache)
        connect(g_bbsCache, &BBSCache::nodeHelpUpdated,
                this, &NodeHelpDialog::onHelpUpdated);

    populateNodes();
    loadSelected();
}


void NodeHelpDialog::populateNodes()
{
    m_nodeCombo->blockSignals(true);
    m_nodeCombo->clear();
    if (g_bbsCache) {
        const QStringList nodes = g_bbsCache->getKnownNodes();
        for (const QString &n : nodes)
            m_nodeCombo->addItem(n);
    }
    // Prefer the node of the current live session so Refresh targets it.
    QString active = liveActiveNode();
    if (!active.isEmpty()) {
        int idx = m_nodeCombo->findText(active);
        if (idx < 0) { m_nodeCombo->insertItem(0, active); idx = 0; }
        m_nodeCombo->setCurrentIndex(idx);
    }
    m_nodeCombo->blockSignals(false);
}


void NodeHelpDialog::loadSelected()
{
    QString node = m_nodeCombo->currentText();
    if (node.isEmpty() || !g_bbsCache) {
        m_view->setPlainText("");
        m_updatedLabel->setText("");
        return;
    }

    QString help = g_bbsCache->getNodeHelp(node);
    if (help.isEmpty()) {
        m_view->setPlainText("No cached \"?\" output for " + node + " yet.\n\n"
                             "Connect to it and press Refresh — or type ? at the "
                             "prompt — and it will be captured here.");
        m_updatedLabel->setText("");
        return;
    }

    m_view->setPlainText(help);
    qint64 ts = g_bbsCache->getNodeHelpUpdated(node);
    m_updatedLabel->setText(ts > 0
        ? "cached " + QDateTime::fromSecsSinceEpoch(ts).toString("yyyy-MM-dd HH:mm")
        : QString());
}


void NodeHelpDialog::onRefresh()
{
    // Fire "?" over the active session; the view updates when the capture
    // completes (onHelpUpdated). If no live session is at a prompt, nothing
    // goes on-air and the cached copy (if any) stays shown.
    liveRequestNodeHelp();
}


void NodeHelpDialog::onHelpUpdated(const QString &node)
{
    if (node == m_nodeCombo->currentText())
        loadSelected();
    else if (m_nodeCombo->findText(node) < 0)
        m_nodeCombo->addItem(node);
}
