// zlib's `deflate`, for raw streams, on every core. The same calls and the same answers.
#ifndef RAWR_MANY_H
#define RAWR_MANY_H
#include <zlib.h>
int many_start(z_stream *s, int level);
int many_deflate(z_stream *s, int flush);
int many_end(z_stream *s);
// Lets the other threads go. For when a ZIP is done.
void many_rest(void);
#endif
