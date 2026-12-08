#pragma once

#include <QString>
#include <QtGlobal>

// What Win7's details pane says about the computer itself when the Computer
// window has nothing selected
namespace ComputerInfo {

QString name();

// Samba's workgroup when one is configured, otherwise WORKGROUP, the name a
// Win7 computer has until it joins another
QString workgroup();

// The processor's marketing name, as Win7 writes it
// ("Intel(R) Core(TM) i7 CPU 920 @ 2.67GHz")
QString processor();

// The memory installed, which Win7 reports rather than what the system can
// use: the online memory blocks, which unlike MemTotal include the memory the
// firmware and the kernel keep for themselves
quint64 installedMemory();

} // namespace ComputerInfo
