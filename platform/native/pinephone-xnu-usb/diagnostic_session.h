/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_DIAGNOSTIC_SESSION_H
#define AHV_USB_DIAGNOSTIC_SESSION_H
#include "native_log_capture.h"
void ahv_diagnostic_session_poll(void);
void ahv_diagnostic_session_prepare(void);
void ahv_diagnostic_session_dump(AhvLogPrint);
#endif
