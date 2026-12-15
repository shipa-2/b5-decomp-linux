#pragma once

#include <Windows.h>

void LinuxQueueMessage(const MSG& lrMessage);
void LinuxSetMessagePump(void (*lpPump)());
