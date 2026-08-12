#include <PS2X_lib.h>
#include <Arduino.h>
#include "ps2.h"

ps2::ps2(int pin0, int pin1, int pin2, int pin3){
  p0 = pin0;
  p1 = pin1;
  p2 = pin2;
  p3 = pin3;
}
int ps2::init() {
  error = ps2x.config_gamepad(p3,p1,p2,p0, true, true);   //setup pins and settings:  GamePad(clock, command, attention, data, Pressures?, Rumble?) check for error
  if(error == 0){
    //Serial.println("Found Controller, configured successful");
    //Serial.println("Try out all the buttons, X will vibrate the controller, faster as you press harder;");
    //Serial.println("holding L1 or R1 will print out the analog stick values.");
    //Serial.println("Go to [url]www.billporter.info[/url] for updates and to report bugs.");
  }
  else if(error == 1){
    //Serial.println("No controller found, check wiring, see readme.txt to enable debug. visit [url]www.billporter.info[/url] for troubleshooting tips");
  }
  else if(error == 2){
    //Serial.println("Controller found but not accepting commands. see readme.txt to enable debug. Visit [url]www.billporter.info[/url] for troubleshooting tips");
  }
  else if(error == 3){
    //Serial.println("Controller refusing to enter Pressures mode, may not support it. ");
  }
  type = ps2x.readType(); 
  switch(type) {
    case 0:
    Serial.println("Unknown Controller type");
    break;
    case 1:
    Serial.println("DualShock Controller Found");
    break;
    case 2:
     Serial.println("GuitarHero Controller Found");
    break;
   }
}
int ps2::process() {
  type = ps2x.readType();
  if(error == 1) //skip loop if no controller found
    return -1; 
  if(type == 2){ //Guitar Hero Controller
   ps2x.read_gamepad();          //read controller 
   if(ps2x.ButtonPressed(GREEN_FRET))
     Serial.println("Green Fret Pressed");
   if(ps2x.ButtonPressed(RED_FRET))
     Serial.println("Red Fret Pressed");
   if(ps2x.ButtonPressed(YELLOW_FRET))
     Serial.println("Yellow Fret Pressed");
   if(ps2x.ButtonPressed(BLUE_FRET))
     Serial.println("Blue Fret Pressed");
   if(ps2x.ButtonPressed(ORANGE_FRET))
     Serial.println("Orange Fret Pressed");
     

    if(ps2x.ButtonPressed(STAR_POWER)){
     Serial.println("Star Power Command");
    }
    if(ps2x.Button(UP_STRUM))          //will be TRUE as long as button is pressed
     Serial.println("Up Strum");
    if(ps2x.Button(DOWN_STRUM))
     Serial.println("DOWN Strum");
  

    if(ps2x.Button(PSB_START)){
      Serial.println("Start is being held");
      return 28;
    }
    if(ps2x.Button(PSB_SELECT))
         Serial.println("Select is being held");

    
    if(ps2x.Button(ORANGE_FRET)) // print stick value IF TRUE
    {
        Serial.print("Wammy Bar Position:");
        Serial.println(ps2x.Analog(WHAMMY_BAR), DEC); 
    } 
  }
  else { //DualShock Controller
    ps2x.read_gamepad(false, vibrate);          //read controller and set large motor to spin at 'vibrate' speed
    if(ps2x.Button(PSB_START)){             //will be TRUE as long as button is pressed
      Serial.println("Start is being held");
      return 28;
    }
    if(ps2x.Button(PSB_SELECT)){
         Serial.println("Select is being held");
    }
    if(ps2x.Button(PSB_PAD_UP)) {         //will be TRUE as long as button is pressed
      Serial.print("Up held this hard: ");
      Serial.println(ps2x.Analog(PSAB_PAD_UP), DEC);
      int hard = ps2x.Analog(PSAB_PAD_UP);
      if(hard == 255) {
        Serial.print(hard);
        return 15;
      }
      return 10;
    }
    if(ps2x.Button(PSB_PAD_DOWN)){
      Serial.print("DOWN held this hard: ");
      Serial.println(ps2x.Analog(PSAB_PAD_DOWN), DEC);
      int hard = ps2x.Analog(PSAB_PAD_DOWN);
      if(hard == 255) {
        Serial.print(hard);
        return -15;
      }
      return -10;
    } 
    if(ps2x.Button(PSB_PAD_RIGHT)){
      Serial.print("Right held this hard: ");
      Serial.println(ps2x.Analog(PSAB_PAD_RIGHT), DEC);
      int hard = atoi(ps2x.Analog(PSAB_PAD_RIGHT));
      if(hard == 255) {
        hard = 20;
        return 20;
      }
      return 16;
    }
    if(ps2x.Button(PSB_PAD_LEFT)){
      Serial.print("LEFT held this hard: ");
      Serial.println(ps2x.Analog(PSAB_PAD_LEFT), DEC);
      int hard = ps2x.Analog(PSAB_PAD_LEFT);
      if(hard == 255) {
        hard = -20;
        return -20;
      }
      return -16;
    }  
    vibrate = ps2x.Analog(PSAB_BLUE);        //this will set the large motor vibrate speed based on 
    if (ps2x.NewButtonState())               //will be TRUE if any button changes state (on to off, or off to on)
    {  
      if(ps2x.Button(PSB_L3)){
        Serial.println("L3 pressed Z axis up");
        return 21;
      }
      if(ps2x.Button(PSB_R3)){
        Serial.println("R3 pressed Z axio down");
        return 22;
      }
      if(ps2x.Button(PSB_L2)){
        Serial.println("L2 pressed: record queue clear");
        return 25;
      }
      if(ps2x.Button(PSB_R2)){
        Serial.println("R2 pressed: do record queue action");
        return 27;
      }
      if(ps2x.Button(PSB_GREEN)){
        Serial.println("Triangle pressed add record position");
        return 26;
      }
    }     
    if(ps2x.NewButtonState(PSB_BLUE))            //will be TRUE if button was JUST pressed OR released
      Serial.println("X just changed");    
    if(ps2x.Button(PSB_L1) || ps2x.Button(PSB_R1)) // print stick values if either is TRUE
    {
      //Serial.print("Stick Values:");
      //Serial.print(ps2x.Analog(PSS_LY), DEC); //Left stick, Y axis. Other options: LX, RY, RX  
      //Serial.print(",");
      //Serial.print(ps2x.Analog(PSS_LX), DEC); 
      //Serial.print(",");
      //Serial.print(ps2x.Analog(PSS_RY), DEC); 
      //Serial.print(",");
      //Serial.println(ps2x.Analog(PSS_RX), DEC); 
      
      if(ps2x.Analog(PSS_LY) == 0) {
        Serial.print("Z axio up");
        return 21;
      }
      if(ps2x.Analog(PSS_LY) == 255) {
        Serial.print("Z axio down");
        return 22;
      }
      if(ps2x.ButtonReleased(PSB_PINK)){           //will be TRUE if button was JUST released
        Serial.println("Square just released,record");
        return 29;
      }
      if(ps2x.ButtonPressed(PSB_RED)){             //will be TRUE if button was JUST pressed
        Serial.println("Circle just pressed,record");
        return 30;
      }
      if(ps2x.Analog(PSS_LX) == 0) {
        Serial.println("axio4 left");
        return 31;
      }
      if(ps2x.Analog(PSS_LX) == 255) {
        Serial.println("axio4 right");
        return 32;
      }
      if(ps2x.Analog(PSS_RY) == 0) {
        Serial.print("axio5");
        return 33;
      }
      if(ps2x.Analog(PSS_RY) == 255) {
        Serial.print("axio5");
        return 34;
      }
      if(ps2x.Analog(PSS_RX) == 0) {
        Serial.println("axio6 left");
        return 36;
      }
      if(ps2x.Analog(PSS_RX) == 255) {
        Serial.println("axio6 right");
        return 35;
      }
    } 
    if(ps2x.ButtonReleased(PSB_PINK)){           //will be TRUE if button was JUST released
      Serial.println("Square just released");
      return 23;
    }
    if(ps2x.ButtonPressed(PSB_RED)){             //will be TRUE if button was JUST pressed
      Serial.println("Circle just pressed");
      return 24;
    }
  }
  return 0;
}
