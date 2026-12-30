/*
 * Stand-in for XojMsgBox: messages go to the console.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>

#include <glib.h>

struct GtkWindow;

class XojMsgBox {
public:
    static void showErrorToUser(GtkWindow*, const std::string& msg) { g_warning("%s", msg.c_str()); }
};
