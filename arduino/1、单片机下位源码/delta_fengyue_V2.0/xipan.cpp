#include <Arduino.h>
#include "xipan.h"

Xipan::Xipan(int pinx) {
  pin = pinx;
  state = false;
  pinMode(pin, OUTPUT);
  digitalWrite(pin , LOW);
}

void Xipan::cmdOn(){
  state = true;
  Serial.println("xipan open");
  digitalWrite(pin, HIGH);
  delay(250);
}

void Xipan::cmdOff(){
  state = false;
  Serial.println("xipan close");
  digitalWrite(pin, LOW);
  delay(250);
}

bool Xipan::getState(){
  return state;
}
