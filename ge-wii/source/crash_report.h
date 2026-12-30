/* crash_report.h: reports crashes. */
#pragma once

void crash_report_init(void); /* call from the main thread */

/* The message if a thread has crashed, otherwise NULL. */
const char *crash_report_text(void);
