#ifndef ViewResetKey_h
#define ViewResetKey_h

// "r" without a click (issue #1076). A view takes its reset key only with the keyboard focus.
// A wheel zoom now gives it the focus, as a click does. An "r" typed elsewhere in the window,
// outside a text field, is handed to the view under the pointer, else to the window's main
// view; the pointer alone never moves the focus, so Delete, the arrows and the other keys stay
// where the user left them.
//
// The same filter keeps VTK's default keys the app does not offer from every VTK view
// (issue #1091): "3" turned a slice into a red/blue stereo pair.

class QWidget;

namespace visivo {

/// Starts the filter. Once, at start-up: it holds for every VTK view made after or before.
void installViewKeys();

/// Registers @p view, a widget that answers "r" itself when it has the focus. @p main: the
/// view that takes the key while the pointer is over none (the image, the 3-D view).
void addResetKeyView(QWidget *view, bool main);

}   // namespace visivo

#endif
