#include "RegionSessionController.h"

#include "RegionTreeRows.h"
#include "SessionDataTree.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPoint>
#include <QStatusBar>

#include <algorithm>

using namespace Qt::StringLiterals;
using visivo::regions::Region;

RegionSessionController::RegionSessionController(QMainWindow *window, SessionDataTree *tree,
                                                 visivo::regions::RegionList *list, Hooks hooks)
    : QObject(window)
    , m_window(window)
    , m_tree(tree)
    , m_list(list)
    , m_hooks(std::move(hooks))
{
    if (!m_tree)
        return;
    connect(m_tree, &SessionDataTree::regionSelected, this, &RegionSessionController::onSelected);
    connect(m_tree, &SessionDataTree::regionVisibilityRequested, this,
            &RegionSessionController::onVisibility);
    connect(m_tree, &SessionDataTree::regionActivated, this,
            &RegionSessionController::onActivated);
    connect(m_tree, &SessionDataTree::regionContextMenuRequested, this,
            &RegionSessionController::showRowMenu);
    connect(m_tree, &SessionDataTree::regionGroupContextMenuRequested, this,
            &RegionSessionController::showGroupMenu);
}

void RegionSessionController::refresh()
{
    if (m_tree)
        m_tree->setRegions(visivo::regions::buildRegionTree(*m_list, m_hooks.summary, m_hooks.measurementStale));
}

void RegionSessionController::analyse(int id)
{
    // The window measures the selected region, through its own gate.
    const QPointer<RegionSessionController> self(this);
    if (editable() && m_list->selectedId() != id) {
        m_list->select(id);
        m_hooks.changed();
    }
    if (self && m_list->find(id) && m_hooks.analyse)
        m_hooks.analyse(id);
}

void RegionSessionController::onActivated(int id)
{
    const Region *r = m_list->find(id);
    if (!r)
        return;
    // What was measured on it, if anything (the statistics of #861); else measure it
    // when it can be; else its properties, as before.
    // A measurement of a shape the region no longer has is not opened: it is made again.
    const bool stale = m_hooks.measurementStale && m_hooks.measurementStale(id);
    if (!stale && m_hooks.openMeasurement && m_hooks.openMeasurement(id))
        return;
    const bool canAnalyse = m_hooks.canAnalyse ? m_hooks.canAnalyse(*r)
                                               : visivo::regions::hasArea(r->shape);
    if (m_hooks.analyse && m_hooks.openMeasurement && canAnalyse) {
        analyse(id);
        return;
    }
    if (m_hooks.properties)
        m_hooks.properties(id);
}

void RegionSessionController::status(const QString &message)
{
    if (m_window)
        m_window->statusBar()->showMessage(message, 5000);
}

std::vector<int> RegionSessionController::idsOf(int batch) const
{
    std::vector<int> ids;
    for (const Region &r : m_list->regions())
        if (batch < 0 || (batch > 0 && r.batch == batch && !r.sourceFile.isEmpty()))
            ids.push_back(r.id);
    return ids;
}

void RegionSessionController::onSelected(int id)
{
    if (!editable() || !m_list->find(id) || m_list->selectedId() == id) {
        this->refresh();   // the tree shows the list's selection again
        return;
    }
    m_list->select(id);
    m_hooks.changed();
}

void RegionSessionController::onVisibility(const QList<int> &ids, bool visible)
{
    // While a drag runs the list is mid-gesture: the box the user clicked goes
    // back to what the list says.
    if (!editable() || m_list->setVisible(std::vector<int>(ids.begin(), ids.end()), visible) == 0) {
        this->refresh();
        return;
    }
    m_hooks.changed();
}

void RegionSessionController::rename(int id)
{
    const Region *r = m_list->find(id);
    if (!r || !m_window)
        return;
    // The dialog runs its own event loop: the window, or the region, may go.
    const QPointer<QMainWindow> guard(m_window);
    const QPointer<RegionSessionController> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(m_window, u"Rename Region"_s, u"Name:"_s,
                                               QLineEdit::Normal, r->name, &ok);
    if (!ok || !guard || !self || !editable())
        return;
    if (m_list->rename(id, name))
        m_hooks.changed();
}

void RegionSessionController::showRowMenu(int id, const QPoint &globalPos)
{
    const Region *r = m_list->find(id);
    if (!r)
        return;
    const bool visible = r->visible;
    // No parent: a stack menu owned by the window would be deleted twice if
    // the window went away while the menu runs its loop.
    QMenu menu;
    menu.setToolTipsVisible(true);
    menu.setTitle(r->name);
    QAction *props = menu.addAction(u"Properties…"_s);
    // Several region rows selected, this one among them: set their style together.
    std::vector<int> picked;
    if (m_tree)
        for (int p : m_tree->selectedRegionIds())
            picked.push_back(p);
    const bool several = picked.size() > 1 && std::find(picked.begin(), picked.end(), id) != picked.end();
    QAction *styleMany = nullptr;
    if (several && m_hooks.style)
        styleMany = menu.addAction(u"Style of %1 Regions…"_s.arg(picked.size()));
    QAction *analyse = menu.addAction(u"Analyse"_s);
    analyse->setEnabled(m_hooks.canAnalyse ? m_hooks.canAnalyse(*r)
                                           : visivo::regions::hasArea(r->shape));
    QAction *clearMeasure = nullptr;
    if (m_hooks.clearMeasurement && m_hooks.hasMeasurement && m_hooks.hasMeasurement(id)) {
        clearMeasure = menu.addAction(u"Clear Statistics"_s);
        clearMeasure->setToolTip(u"Forget the numbers measured on this region. The region stays; "
                                 u"Analyse, or a double-click on its Session Data row, measures it again."_s);
    }
    menu.addSeparator();
    QAction *rename = menu.addAction(u"Rename…"_s);
    QAction *toggle = menu.addAction(visible ? u"Hide"_s : u"Show"_s);
    QAction *background = menu.addAction(u"Background Region"_s);
    background->setCheckable(true);
    background->setChecked(visivo::regions::isBackground(*r));
    QAction *remove = menu.addAction(u"Delete"_s);
    menu.addSeparator();
    QAction *exportOne = menu.addAction(u"Export…"_s);
    for (QAction *a : { rename, toggle, remove, background })
        a->setEnabled(editable());
    background->setEnabled(editable() && visivo::regions::hasArea(r->shape));
    const QPointer<RegionSessionController> self(this);
    QAction *chosen = menu.exec(globalPos);
    if (!self || !chosen || !m_list->find(id))
        return;
    if (chosen == props) {
        if (m_hooks.properties)
            m_hooks.properties(id);
    } else if (styleMany && chosen == styleMany) {
        // The rows may have changed while the menu ran: the ones still listed.
        std::vector<int> still;
        for (int p : picked)
            if (m_list->find(p))
                still.push_back(p);
        if (!still.empty())
            m_hooks.style(still);
    } else if (chosen == analyse) {
        this->analyse(id);
    } else if (clearMeasure && chosen == clearMeasure) {
        m_hooks.clearMeasurement(id);
    } else if (chosen == rename) {
        this->rename(id);
    } else if (chosen == toggle) {
        if (editable() && m_list->setVisible(id, !visible))
            m_hooks.changed();
    } else if (chosen == background) {
        // Region flux (issue #401) subtracts the nearest background region.
        if (editable() && m_list->setBackground(id, background->isChecked()))
            m_hooks.changed();
    } else if (chosen == remove) {
        if (!editable())
            return;
        const QString name = m_list->find(id)->name;
        if (m_list->remove(id)) {
            m_hooks.changed();
            if (self)
                this->status(u"%1 deleted (Undo brings it back)."_s.arg(name));
        }
    } else if (chosen == exportOne) {
        if (m_hooks.exportRegions)
            m_hooks.exportRegions({ id });
    }
}

void RegionSessionController::showGroupMenu(int batch, const QPoint &globalPos)
{
    const std::vector<int> ids = idsOf(batch);
    if (ids.empty())
        return;
    int hidden = 0;
    for (int id : ids)
        if (const Region *r = m_list->find(id); r && !r->visible)
            ++hidden;
    const int n = int(ids.size());
    QMenu menu;
    QAction *styleAll = menu.addAction(n == 1 ? u"Style…"_s : u"Style of %1 Regions…"_s.arg(n));
    styleAll->setEnabled(bool(m_hooks.style));
    menu.addSeparator();
    QAction *showAll = menu.addAction(u"Show All"_s);
    QAction *hideAll = menu.addAction(u"Hide All"_s);
    showAll->setEnabled(hidden > 0 && editable());
    hideAll->setEnabled(hidden < n && editable());
    menu.addSeparator();
    QAction *deleteAll = menu.addAction(n == 1 ? u"Delete"_s : u"Delete All %1"_s.arg(n));
    deleteAll->setEnabled(editable());
    menu.addSeparator();
    QAction *exportAll = menu.addAction(u"Export All…"_s);
    const QPointer<RegionSessionController> self(this);
    QAction *chosen = menu.exec(globalPos);
    // The list may have changed while the menu was open: act on what is left
    // of the group now.
    if (!self || !chosen)
        return;
    const std::vector<int> now = idsOf(batch);
    if (now.empty())
        return;
    if (chosen == styleAll) {
        if (m_hooks.style)
            m_hooks.style(now);
    } else if (chosen == showAll || chosen == hideAll) {
        if (editable() && m_list->setVisible(now, chosen == showAll) > 0)
            m_hooks.changed();
    } else if (chosen == deleteAll) {
        if (!editable())
            return;
        const int gone = m_list->removeAll(now);
        if (gone > 0) {
            m_hooks.changed();
            if (self)
                this->status(u"%1 region(s) deleted (Undo brings them back)."_s.arg(gone));
        }
    } else if (chosen == exportAll) {
        if (m_hooks.exportRegions)
            m_hooks.exportRegions(now);
    }
}
