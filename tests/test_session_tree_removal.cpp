// test_session_tree_removal.cpp
// "Remove from Session" in the Session Data tree (issue #580): the Delete key
// and the context-menu entry reach the window's handler with the selected
// products, the question is asked only when something would be lost, and what
// the handler left in the registry goes from the tree.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "SessionDataTree.h"

#include "OverlayTreeRows.h"
#include "app/ProductRegistry.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardItemModel>
#include <QTest>
#include <QTimer>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTreeView>

#include <functional>

using namespace Qt::StringLiterals;

// The tree asks the cache for a dataset's thumbnail. The real one grabs OpenGL
// widgets, which this test does not link: no thumbnail is a valid answer.
namespace ThumbnailCache {
QPixmap load(const QString &, int, int)
{
    return QPixmap();
}
} // namespace ThumbnailCache

namespace {

const QString kDataset = u"/data/cube.fits"_s;

/// Answer the question the tree opens: click the button called @p text as soon
/// as a modal message box is up. @p seen tells the test whether one ever was.
void answerWith(const QString &text, bool *seen, int attempts = 40)
{
    QTimer::singleShot(25, [text, seen, attempts]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            if (attempts > 0)
                answerWith(text, seen, attempts - 1);
            return;
        }
        if (seen)
            *seen = true;
        for (QAbstractButton *b : box->buttons())
            if (b->text() == text || (text.isEmpty() && box->standardButton(b) == QMessageBox::Cancel)) {
                b->click();
                return;
            }
        box->reject();
    });
}

/// Answer the questions the tree opens, one after the other: whenever a modal
/// box is up, run @p before(index) (job updates arriving while it is open),
/// then click the button called texts[index]. @p asked counts the boxes.
void answerEach(const QStringList &texts, const std::function<void(int)> &before, int *asked,
                int index = 0, int attempts = 80)
{
    QTimer::singleShot(25, [texts, before, asked, index, attempts]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            if (attempts > 0)
                answerEach(texts, before, asked, index, attempts - 1);
            return;
        }
        ++*asked;
        if (before)
            before(index);
        for (QAbstractButton *b : box->buttons())
            if (b->text() == texts.at(index)) {
                b->click();
                break;
            }
        if (index + 1 < texts.size())
            answerEach(texts, before, asked, index + 1);
    });
}

/// A product the way a tool registers it. @p permanent: a Workspace Export.
QString addProduct(const QString &id, bool permanent, const QStringList &dependsOn = {})
{
    AnalysisProduct p;
    p.productId = id;
    p.parentKey = kDataset;
    p.parentLabel = u"cube.fits"_s;
    p.kind = u"moment"_s;
    p.label = id;
    if (permanent)
        p.params.insert(u"Storage"_s, u"Workspace Exports"_s);
    ProductRegistry::instance().registerProduct(p);
    if (!dependsOn.isEmpty())
        ProductRegistry::instance().setDependsOn(id, dependsOn);
    return id;
}

QModelIndex rowOf(QTreeView *view, const QString &productId)
{
    QAbstractItemModel *m = view->model();
    for (int r = 0; r < m->rowCount(); ++r) {
        const QModelIndex root = m->index(r, 0);
        for (int i = 0; i < m->rowCount(root); ++i) {
            const QModelIndex idx = m->index(i, 0, root);
            if (idx.data(Qt::UserRole + 1).toString() == productId)
                return idx;
        }
    }
    return {};
}

void select(QTreeView *view, const QStringList &ids)
{
    view->selectionModel()->clearSelection();
    for (const QString &id : ids) {
        const QModelIndex idx = rowOf(view, id);
        view->selectionModel()->select(idx, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        view->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
    }
}

void clearRegistry()
{
    for (const AnalysisProduct &p : ProductRegistry::instance().all())
        ProductRegistry::instance().removeProduct(p.productId);
}

} // namespace

class TestSessionTreeRemoval : public QObject
{
    Q_OBJECT

private:
    SessionDataTree *m_tree = nullptr;
    QTreeView *m_view = nullptr;
    QStringList m_removed;   ///< what the handler was asked to remove, in calls

    void build()
    {
        clearRegistry();
        m_removed.clear();
        delete m_tree;
        m_tree = new SessionDataTree;
        m_tree->setCurrentDataset(kDataset, u"cube.fits"_s, u"CUBE"_s);
        m_tree->resize(300, 300);
        m_tree->show();
        m_view = m_tree->findChild<QTreeView *>();
        QVERIFY(m_view);
    }

    visivo::removal::Handler recordingHandler()
    {
        visivo::removal::Handler h;
        h.remove = [this](const QStringList &ids) { m_removed << ids.join(u","_s); };
        return h;
    }

private slots:
    void cleanup()
    {
        delete m_tree;
        m_tree = nullptr;
        clearRegistry();
    }

    void registeringAnIdAgainReplacesTheRow()
    {
        // A tool that rebuilds its product (the kinematic overlay) registers the same stable
        // id: one row, updated, never a second one (#984).
        build();
        addProduct(u"kin"_s, false);
        AnalysisProduct p = ProductRegistry::instance().product(u"kin"_s);
        p.label = u"rebuilt"_s;
        p.params.insert(u"Model"_s, u"second"_s);
        ProductRegistry::instance().registerProduct(p);
        int rows = 0;
        for (const AnalysisProduct &q : ProductRegistry::instance().all())
            rows += q.productId == u"kin"_s ? 1 : 0;
        QCOMPARE(rows, 1);
        QCOMPARE(ProductRegistry::instance().product(u"kin"_s).label, u"rebuilt"_s);
        // Its params can also be amended in place (the residual line arrives after the build).
        QVariantMap params = ProductRegistry::instance().product(u"kin"_s).params;
        params.insert(u"Residual"_s, u"median 3"_s);
        ProductRegistry::instance().setParams(u"kin"_s, params);
        QCOMPARE(ProductRegistry::instance().product(u"kin"_s).params.value(u"Model"_s).toString(),
                 u"second"_s);
        QVERIFY(ProductRegistry::instance().product(u"kin"_s).params.contains(u"Residual"_s));
    }

    void deleteKey_removesTheSelectedProductsInTreeOrder()
    {
        build();
        addProduct(u"a"_s, true);
        addProduct(u"b"_s, true);
        addProduct(u"c"_s, true);
        m_tree->setRemovalHandler(recordingHandler());

        select(m_view, { u"c"_s, u"a"_s });   // clicked in the other order
        QCOMPARE(m_tree->selectedProductIds(), (QStringList{ u"a"_s, u"c"_s }));
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_COMPARE(m_removed, (QStringList{ u"a,c"_s }));   // saved: nothing asked

        // What the handler left in the registry goes, and the row with it.
        QVERIFY(!ProductRegistry::instance().product(u"a"_s).productId.size());
        QVERIFY(!ProductRegistry::instance().product(u"c"_s).productId.size());
        QVERIFY(!rowOf(m_view, u"a"_s).isValid());
        QVERIFY(!rowOf(m_view, u"c"_s).isValid());
        QVERIFY(rowOf(m_view, u"b"_s).isValid());
    }

    void enterKey_doesWhatADoubleClickDoes()
    {
        // A product with no window is reopened from its file: that is the row's default
        // action, and Enter on the current row asks for it like a double-click does.
        build();
        addProduct(u"a"_s, true);
        QStringList reopened;
        connect(m_tree, &SessionDataTree::productReopenRequested, this,
                [&reopened](const QString &id) { reopened << id; });
        select(m_view, { u"a"_s });
        m_view->setFocus();
        QTest::keyClick(m_view, Qt::Key_Return);
        QTRY_COMPARE(reopened, (QStringList{ u"a"_s }));
        QTest::keyClick(m_view, Qt::Key_Enter);
        QTRY_COMPARE(reopened, (QStringList{ u"a"_s, u"a"_s }));
        // The same row by double-click gives the same answer.
        emit m_view->doubleClicked(rowOf(m_view, u"a"_s));
        QCOMPARE(reopened.size(), 3);
    }

    void click_onAViewRowAsksToSeeIt()
    {
        // A click on "2D Slice", also when it is the current row already (#1106); not a
        // right click, nor a Ctrl click that selects, nor a product row.
        build();
        addProduct(u"a"_s, true);
        QStringList clicked;
        connect(m_tree, &SessionDataTree::viewRowClicked, this,
                [&clicked](const QString &tag) { clicked << tag; });
        QVERIFY(m_tree->selectForView(u"slice2d"_s, QString()));
        const QPoint slice = m_view->visualRect(m_view->currentIndex()).center();
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, Qt::NoModifier, slice);
        QTest::mouseClick(m_view->viewport(), Qt::RightButton, Qt::NoModifier, slice);
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, Qt::ControlModifier, slice);
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, Qt::NoModifier,
                          m_view->visualRect(rowOf(m_view, u"a"_s)).center());
        QCOMPARE(clicked, (QStringList{ u"slice2d"_s }));
    }

    void enterKey_leavesAnEditorItsOwnEnter()
    {
        build();
        addProduct(u"a"_s, true);
        QStringList reopened;
        connect(m_tree, &SessionDataTree::productReopenRequested, this,
                [&reopened](const QString &id) { reopened << id; });
        select(m_view, { u"a"_s });
        auto *model = qobject_cast<QStandardItemModel *>(m_view->model());
        QVERIFY(model);
        QStandardItem *item = model->itemFromIndex(rowOf(m_view, u"a"_s));
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        m_view->setEditTriggers(QAbstractItemView::AllEditTriggers);
        m_view->edit(rowOf(m_view, u"a"_s));
        QVERIFY(m_view->findChild<QLineEdit *>());   // the editor is open
        QTest::keyClick(m_view, Qt::Key_Return);
        QTest::qWait(50);
        QVERIFY(reopened.isEmpty());
    }

    void backspace_doesTheSame()
    {
        build();
        addProduct(u"a"_s, true);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"a"_s });
        QTest::keyClick(m_view, Qt::Key_Backspace);
        QTRY_COMPARE(m_removed, (QStringList{ u"a"_s }));
    }

    void withoutAHandler_theKeyDoesNothing()
    {
        build();
        addProduct(u"a"_s, true);
        select(m_view, { u"a"_s });
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTest::qWait(50);
        QVERIFY(rowOf(m_view, u"a"_s).isValid());
    }

    void aProductNotSavedPermanently_asksAndCancelKeepsIt()
    {
        build();
        addProduct(u"m"_s, false);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"m"_s });

        bool asked = false;
        answerWith(QString(), &asked);   // Cancel
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(asked);
        QTest::qWait(50);
        QVERIFY(m_removed.isEmpty());
        QVERIFY(rowOf(m_view, u"m"_s).isValid());
    }

    void aProductNotSavedPermanently_asksAndRemoveGoes()
    {
        build();
        addProduct(u"m"_s, false);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"m"_s });

        bool asked = false;
        answerWith(u"Remove"_s, &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(asked);
        QTRY_COMPARE(m_removed, (QStringList{ u"m"_s }));
        QVERIFY(!rowOf(m_view, u"m"_s).isValid());
    }

    void whatWasMadeFromIt_isOfferedAndTheChoiceIsHonoured()
    {
        build();
        addProduct(u"model"_s, true);
        addProduct(u"resid"_s, true, { u"model"_s });
        m_tree->setRemovalHandler(recordingHandler());

        // Only the one asked for.
        select(m_view, { u"model"_s });
        bool asked = false;
        answerWith(u"Remove Only These"_s, &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(asked);
        QTRY_COMPARE(m_removed, (QStringList{ u"model"_s }));
        QVERIFY(rowOf(m_view, u"resid"_s).isValid());

        // With what was made from it. The model is back for the second try.
        m_removed.clear();
        addProduct(u"model"_s, true);
        addProduct(u"resid"_s, true, { u"model"_s });
        select(m_view, { u"model"_s });
        asked = false;
        answerWith(u"Remove With What Was Made From Them"_s, &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(asked);
        QTRY_COMPARE(m_removed, (QStringList{ u"model,resid"_s }));
        QVERIFY(!rowOf(m_view, u"resid"_s).isValid());
    }

    // Job updates arrive inside the question's event loop (#616): what goes is
    // what was shown, checked against the registry again after the answer.
    void aProductThatStartedRunningUnderTheQuestion_stays()
    {
        build();
        addProduct(u"m"_s, false);
        addProduct(u"n"_s, false);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"m"_s, u"n"_s });
        int asked = 0;
        answerEach({ u"Remove"_s },
                   [](int) { ProductRegistry::instance().setStatus(u"m"_s, u"running"_s, 0.2); },
                   &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_COMPARE(asked, 1);
        QTRY_COMPARE(m_removed, (QStringList{ u"n"_s }));
        QVERIFY(rowOf(m_view, u"m"_s).isValid());
        QVERIFY(!rowOf(m_view, u"n"_s).isValid());
    }

    void aProductReplacedUnderTheQuestion_stays()
    {
        build();
        addProduct(u"m"_s, false);
        addProduct(u"n"_s, false);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"m"_s, u"n"_s });
        int asked = 0;
        answerEach({ u"Remove"_s },
                   [](int) {
                       // Another run lands in m's slot, with its own task.
                       AnalysisProduct p = ProductRegistry::instance().product(u"m"_s);
                       p.taskId = u"task-2"_s;
                       p.label = u"m (second run)"_s;
                       ProductRegistry::instance().registerProduct(p);
                   },
                   &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_COMPARE(asked, 1);
        QTRY_COMPARE(m_removed, (QStringList{ u"n"_s }));
        QCOMPARE(ProductRegistry::instance().product(u"m"_s).taskId, u"task-2"_s);
    }

    void aNewDependantUnderTheQuestion_isAskedAboutAgain()
    {
        build();
        addProduct(u"model"_s, true);
        addProduct(u"resid"_s, true, { u"model"_s });
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"model"_s });
        int asked = 0;
        const QString all = u"Remove With What Was Made From Them"_s;
        answerEach({ all, all },
                   [](int index) {
                       if (index == 0)   // made while the first question is open
                           addProduct(u"late"_s, true, { u"resid"_s });
                   },
                   &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_COMPARE(asked, 2);
        // The second question named it: now it goes with the others.
        QTRY_COMPARE(m_removed, (QStringList{ u"model,resid,late"_s }));
        QVERIFY(!rowOf(m_view, u"late"_s).isValid());
    }

    void aNewDependantUnderTheQuestion_isLeftWhenOnlyTheseWasChosen()
    {
        build();
        addProduct(u"model"_s, true);
        addProduct(u"resid"_s, true, { u"model"_s });
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"model"_s });
        int asked = 0;
        answerEach({ u"Remove Only These"_s },
                   [](int) { addProduct(u"late"_s, true, { u"model"_s }); }, &asked);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_COMPARE(asked, 1);
        QTRY_COMPARE(m_removed, (QStringList{ u"model"_s }));
        QVERIFY(rowOf(m_view, u"late"_s).isValid());
        QVERIFY(rowOf(m_view, u"resid"_s).isValid());
    }

    void theOwnerGoingAwayUnderTheQuestion_isSafe()
    {
        build();
        addProduct(u"m"_s, false);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"m"_s });

        // Delete the tree while its confirmation is open: the box goes with its
        // parent and the removal must neither touch the freed tree nor remove.
        bool gone = false;
        std::function<void(int)> closeOwner = [&](int attempts) {
            QTimer::singleShot(25, [&, attempts]() {
                if (QApplication::activeModalWidget()) {
                    delete m_tree;
                    m_tree = nullptr;
                    m_view = nullptr;
                    gone = true;
                } else if (attempts > 0) {
                    closeOwner(attempts - 1);
                }
            });
        };
        closeOwner(40);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(gone);
        QTest::qWait(100);
        QVERIFY(m_removed.isEmpty());
        QVERIFY(!ProductRegistry::instance().product(u"m"_s).productId.isEmpty());
    }

    void theWindowCanRefuse_andTheUserIsTold()
    {
        build();
        addProduct(u"master"_s, true);
        visivo::removal::Handler h = recordingHandler();
        h.refuse = [](const AnalysisProduct &) { return u"it is the image the window opened on"_s; };
        m_tree->setRemovalHandler(h);
        select(m_view, { u"master"_s });

        bool told = false;
        answerWith(u"OK"_s, &told);
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTRY_VERIFY(told);
        QVERIFY(m_removed.isEmpty());
        QVERIFY(rowOf(m_view, u"master"_s).isValid());
    }

    void aDatasetRoot_isNotAProduct()
    {
        build();
        addProduct(u"a"_s, true);
        m_tree->setRemovalHandler(recordingHandler());
        m_view->selectionModel()->clearSelection();
        m_view->selectionModel()->select(m_view->model()->index(0, 0), QItemSelectionModel::Select);
        QVERIFY(m_tree->selectedProductIds().isEmpty());
        QTest::keyClick(m_view, Qt::Key_Delete);
        QTest::qWait(50);
        QVERIFY(m_removed.isEmpty());
    }

    void menuEntry_actsOnTheSelectionWhenTheRowIsInIt()
    {
        build();
        addProduct(u"a"_s, true);
        addProduct(u"b"_s, true);
        addProduct(u"c"_s, true);
        m_tree->setRemovalHandler(recordingHandler());

        select(m_view, { u"a"_s, u"b"_s });
        QMenu inSelection;
        m_tree->appendRemoveAction(&inSelection, u"b"_s);
        QCOMPARE(inSelection.actions().size(), 1);
        QCOMPARE(inSelection.actions().first()->text(), u"Remove 2 Items from Session"_s);
        inSelection.actions().first()->trigger();
        QCOMPARE(m_removed, (QStringList{ u"a,b"_s }));

        // A row outside the selection is alone.
        build();
        addProduct(u"a"_s, true);
        addProduct(u"c"_s, true);
        m_tree->setRemovalHandler(recordingHandler());
        select(m_view, { u"a"_s });
        QMenu outside;
        m_tree->appendRemoveAction(&outside, u"c"_s);
        QCOMPARE(outside.actions().first()->text(), u"Remove from Session"_s);
        outside.actions().first()->trigger();
        QCOMPARE(m_removed, (QStringList{ u"c"_s }));
    }

    void menuEntry_isAbsentWithoutAHandlerOrForAViewRow()
    {
        build();
        addProduct(u"a"_s, true);
        QMenu none;
        m_tree->appendRemoveAction(&none, u"a"_s);
        QVERIFY(none.isEmpty());

        m_tree->setRemovalHandler(recordingHandler());
        QMenu view;
        m_tree->appendRemoveAction(&view, QString());   // an intrinsic view has no product id
        QVERIFY(view.isEmpty());
    }

    // A long product list must not take the whole left column (#740): the tree is as tall
    // as its rows up to the cap the column gives it, scrolls past it, and can be squeezed to
    // a few rows (its minimum is not its rows' height, so a bottom dock can take room).
    void heightCap_limitsTheTreeAndItScrollsPastIt()
    {
        build();
        for (int i = 0; i < 20; ++i)
            addProduct(u"p%1"_s.arg(i), true);
        m_tree->resize(300, 1500);
        QTRY_VERIFY(m_view->height() > 300);   // as tall as its rows
        const int whole = m_view->height();

        m_tree->setHeightCap(150);
        QTRY_COMPARE(m_view->height(), 150);
        QTRY_VERIFY(m_view->verticalScrollBar()->maximum() > 0);

        m_tree->setHeightCap(0);               // no cap: back to its rows
        QTRY_COMPARE(m_view->height(), whole);

        // Rows added under a cap do not grow the tree past it.
        m_tree->setHeightCap(150);
        addProduct(u"more"_s, true);
        QTRY_COMPARE(m_view->height(), 150);
    }

    void theTreeCanBeSqueezedBelowItsRows()
    {
        build();
        for (int i = 0; i < 20; ++i)
            addProduct(u"p%1"_s.arg(i), true);
        m_tree->resize(300, 1500);
        QTRY_VERIFY(m_view->height() > 300);
        QVERIFY(m_tree->minimumSizeHint().height() < 200);   // not the rows' height
        m_tree->resize(300, 140);
        QTRY_COMPARE(m_view->height(), 140);
    }

    void pressingTheCurrentOverlayRowSelectsItAgain()
    {
        // The catalogue table can move to another overlay while the tree keeps the old row
        // current; pressing that row again changes nothing for the model, yet it must still tell
        // the window which overlay Clear and Export are about.
        build();
        visivo::overlays::OverlayTreeView view;
        for (const char *key : { "cat:1", "cat:2" }) {
            visivo::overlays::OverlayRow row;
            row.key = QString::fromLatin1(key);
            row.text = row.key;
            view.rows.push_back(row);
        }
        m_tree->setOverlays(view);
        m_view->expandAll();
        // The tree's rows, depth first: the one whose text is the overlay's.
        const std::function<QModelIndex(const QModelIndex &, const QString &)> find =
                [&](const QModelIndex &parent, const QString &text) -> QModelIndex {
            QAbstractItemModel *m = m_view->model();
            for (int r = 0; r < m->rowCount(parent); ++r) {
                const QModelIndex idx = m->index(r, 0, parent);
                if (idx.data(Qt::DisplayRole).toString().contains(text))
                    return idx;
                if (const QModelIndex hit = find(idx, text); hit.isValid())
                    return hit;
            }
            return {};
        };
        const auto overlayRow = [&](int i) { return find({}, u"cat:%1"_s.arg(i + 1)); };
        const QModelIndex first = overlayRow(0);
        QVERIFY(first.isValid());
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, {}, m_view->visualRect(first).center());
        QCOMPARE(m_view->currentIndex(), first);
        QSignalSpy spy(m_tree, &SessionDataTree::overlaySelected);
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, {}, m_view->visualRect(first).center());
        QVERIFY(spy.count() >= 1);
        QCOMPARE(spy.last().at(0).toString(), u"cat:1"_s);
    }
};

QTEST_MAIN(TestSessionTreeRemoval)
#include "test_session_tree_removal.moc"
