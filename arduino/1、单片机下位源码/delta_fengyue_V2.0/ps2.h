#include <PS2X_lib.h>

class ps2 {
  public:
  ps2(int pin0, int pin1, int pin2, int pin3);
  int process();
  int init();
  private:
  int p0;
  int p1;
  int p2;
  int p3;
  PS2X ps2x;
  int error = 0; 
  byte type = 0;
  byte vibrate = 0;
};
