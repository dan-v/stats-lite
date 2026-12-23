#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include "gfx.h"
// Writes a canvas over an opaque backdrop, magnified z times.
static void write_png(const canvas_t *c, const char *path, uint32_t backdrop, int z) {
  uint32_t *o = malloc((size_t)c->w * c->h * 4 * z * z); int W = c->w * z;
  for (int y = 0; y < c->h * z; y++) for (int x = 0; x < W; x++) { uint32_t s = c->px[(y / z) * c->stride + x / z], ia = 255 - (s >> 24), r = 0; for (int k = 0; k < 24; k += 8) r |= (((s >> k & 255) + (backdrop >> k & 255) * ia / 255) & 255) << k; o[y * W + x] = r | 0xff000000u; }
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CGContextRef g = CGBitmapContextCreate(o, W, c->h * z, 8, W * 4, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little); CGImageRef im = CGBitmapContextCreateImage(g);
  CFStringRef p = CFStringCreateWithCString(NULL, path, kCFStringEncodingUTF8); CFURLRef u = CFURLCreateWithFileSystemPath(NULL, p, kCFURLPOSIXPathStyle, false); CGImageDestinationRef d = CGImageDestinationCreateWithURL(u, CFSTR("public.png"), 1, NULL); CGImageDestinationAddImage(d, im, NULL); CGImageDestinationFinalize(d); CFRelease(d); CFRelease(u); CFRelease(p); CGImageRelease(im); CGContextRelease(g); CGColorSpaceRelease(cs); free(o); }
