#ifndef HANZA_DISPLAY_H
#define HANZA_DISPLAY_H

#include "exception.h"

void show_message(const struct framebuffer *fb, const char *message, size_t length);
void show_accident(const struct framebuffer *fb, const struct exception *event);
void format_hex(char out[19], uint64_t value);

#endif
