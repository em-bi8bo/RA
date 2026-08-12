#include <SPI.h>
#include <SD.h>
#include "command.h"
class SDCard {
  public:
    SDCard(int port);
    int writeCard(String filename, String data);
    String readCard(String filename);
    int initCard(String filename);
    String transToString(Cmd cmd);
    int closeFile();
    int removeFile();
  private:
    File myFile;
    int pin;
};
