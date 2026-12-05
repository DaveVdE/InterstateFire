#include <Arduino.h>

// Pimoroni Interstate 75 W (RP2350) with a 128x64 panel, driven by PIO + DMA.
#include "hub75_pio.h"

#define WIDTH   128
#define HEIGHT  64

Hub75 matrix(WIDTH, HEIGHT);
typedef uint32_t pixel_t;

// 1 if the panel is mounted on its side, so the flames rise along the long
// axis. Set to 0 if it is mounted upright.
#ifndef FIRE_ROTATED
#define FIRE_ROTATED 1
#endif

#if FIRE_ROTATED
  #define FIRE_WIDTH  HEIGHT
  #define FIRE_HEIGHT (WIDTH + 1)
#else
  #define FIRE_WIDTH  WIDTH
  #define FIRE_HEIGHT (HEIGHT + 1)
#endif
#define MAX_FPS 25

pixel_t palette[256];

uint8_t fire[FIRE_HEIGHT][FIRE_WIDTH];

// Heat retained per row (the sum of four neighbours is scaled by 32/132, i.e.
// 128/132 of their average). That was tuned for a 64-row fire; for other
// lengths the per-row retention is rescaled so the flames always reach the
// same fraction of the panel. Stored as 10-bit fixed point of retention / 4.
int coolingFactor;

pixel_t HSLtoPixel(float H, float S, float V) {
  float s = S/100;
  float v = V/100;
  float C = s*v;
  float X = C*(1-fabsf(fmodf(H/60.0, 2)-1));
  float m = v-C;
  float r,g,b;

  if(H >= 0 && H < 60){
      r = C,g = X,b = 0;
  }
  else if(H >= 60 && H < 120){
      r = X,g = C,b = 0;
  }
  else if(H >= 120 && H < 180){
      r = 0,g = C,b = X;
  }
  else if(H >= 180 && H < 240){
      r = 0,g = X,b = C;
  }
  else if(H >= 240 && H < 300){
      r = X,g = 0,b = C;
  }
  else{
      r = C,g = 0,b = X;
  }
  int R = (r+m)*255;
  int G = (g+m)*255;
  int B = (b+m)*255;

  return Hub75::colorLinear(R, G, B);  
}

void setup() {
  // put your setup code here, to run once:
  coolingFactor = (int)(powf(128.0f / 132.0f, 64.0f / (FIRE_HEIGHT - 1)) * 256.0f + 0.5f);

  matrix.begin();

  // Calculate palette
  for (int index = 0; index < 128; ++index) {
    palette[index] = HSLtoPixel(index / 6, 100, (index * 2.0) * 100 / 256);
  }

  for (int index = 128; index < 256; ++index) {
    palette[index] = HSLtoPixel(index / 6, (384 - index) * 100 / 256, 100);
  }

  // Clear buffer
  for (int y = 0; y < FIRE_HEIGHT; ++y) {
    for (int x = 0; x < FIRE_WIDTH; ++x) {
      fire[y][x] = 0;
    }
  }
}

uint32_t prevTime = 0;

void loop() {
  uint32_t t;
  while(((t = micros()) - prevTime) < (1000000L / MAX_FPS));
  prevTime = t;

  // Randomize bottom row
  for (int x = 0; x < FIRE_WIDTH; ++x) {
    int n = random(4) + 1;
    fire[FIRE_HEIGHT - 1][x] = n * n * n * n - 1;
  }

  //do the fire calculations for every pixel, from top to bottom
  for(int y = 0; y < FIRE_HEIGHT - 1; y++)
  for(int x = 0; x < FIRE_WIDTH; x++)
  {
    // Once in a great while, add in a white spot.
    // Height is normalised to 64 rows so the density doesn't change with panel size.
    uint32_t yn = (uint32_t)y * 64 / (FIRE_HEIGHT - 1);
    if (random(100000000) < (long)(yn * yn * yn * yn / 1000)) { // Desperate attempt to bias then to the bottom.
      fire[y][x] = 255;
    }
    else {
      fire[y][x] =
        ((fire[(y + 1) % FIRE_HEIGHT][(x - 1 + FIRE_WIDTH) % FIRE_WIDTH]
        + fire[(y + 1) % FIRE_HEIGHT][(x) % FIRE_WIDTH]
        + fire[(y + 1) % FIRE_HEIGHT][(x + 1) % FIRE_WIDTH]
        + fire[(y + 2) % FIRE_HEIGHT][(x) % FIRE_WIDTH])
        * coolingFactor) >> 10;
    }
  }

  // Draw fire
  for (int y = 0; y < FIRE_HEIGHT - 1; ++y) {
    for (int x = 0; x < FIRE_WIDTH; ++x) {
#if FIRE_ROTATED
      // Things are rotated 90 CCW
      matrix.setPixel(y, x, palette[fire[y][x]]);
#else
      matrix.setPixel(x, y, palette[fire[y][x]]);
#endif
    }
  }

  // No show() needed: the PIO/DMA engine scans the buffer continuously.
}