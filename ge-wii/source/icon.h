/* icon.h: the picture for the Homebrew Channel, made from the user's own ROM. */
#ifndef ICON_H
#define ICON_H

/* program: where this program was started from, may be NULL. Does nothing if there is an icon already. */
void icon_init(const char *program, const char *device);
/* Call a few times per second from the main thread. */
void icon_update(void);

#endif
