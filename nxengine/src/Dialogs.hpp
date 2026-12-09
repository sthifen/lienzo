#pragma once
// Puente para Lienzo: los mensajes de progreso del motor van a una función que pone la app.
#include <functional>
#include <string>

namespace nxi {
extern std::function<void(const std::string&)> g_status;
}
inline void DisplayLoading(const std::string& msg) {
    if (nxi::g_status) nxi::g_status(msg);
}
