#include "sdcard.h"
#include <SPI.h>
#include <SD.h>

SDCard::SDCard(int port) {
  pin = port;    
}

int SDCard::initCard(String filename){
   if (SD.exists("test1.txt")) {
      Serial.println("test1.txt exists.");
    } else {
      Serial.println("test1.txt doesn't exist.");
      myFile = SD.open("test1.txt", FILE_WRITE);
      myFile.close();
    }
    return 0;
}

int SDCard::writeCard(String filename, String data) {
    myFile = SD.open(filename, FILE_WRITE);
    if (myFile) {
      Serial.println("writeCard");
      myFile.println(data);
    }
    myFile.close();
    return 0;
}

int SDCard::closeFile(){
  myFile.close();
  return 0;
}

String SDCard::transToString(Cmd cmd) {
  String cmdStr = "";
  cmdStr = cmd.id + String(cmd.num);
  if(!isnan(cmd.valueX)) {
    cmdStr = cmdStr + " X" + String(cmd.valueX);
  }
  if(!isnan(cmd.valueY)) {
    cmdStr = cmdStr + " Y" + String(cmd.valueY);
  }
  if(!isnan(cmd.valueZ)) {
    cmdStr = cmdStr + " Z" + String(cmd.valueZ);
  }
  if(!isnan(cmd.valueE)) {
    cmdStr = cmdStr + " E" + String(cmd.valueE);
  }
  if(cmd.valueF != 0) {
    cmdStr = cmdStr + " F" + String(cmd.valueF);
  }
  if(cmd.valueS != 0) {
    cmdStr = cmdStr + " S" + String(cmd.valueS);
  }
  Serial.println(cmdStr);
  return cmdStr;
}

String SDCard::readCard(String filename){
    myFile = SD.open(filename);
    String strcmd = "";
    if (myFile) {
      Serial.println("readCard0");
      char c = ' ';
      while (myFile.available()) {
        c = myFile.read();
        strcmd = strcmd + c;
      }
    } else {
      Serial.println("error opening test.txt");
    }
    myFile.close();
    return strcmd;
}

int SDCard::removeFile() {
    if (SD.exists("test1.txt")) {
      SD.remove("test1.txt");
      Serial.println("test1.txt remove.");
    } else {
      Serial.println("test1.txt doesn't exist.");
    }
}

