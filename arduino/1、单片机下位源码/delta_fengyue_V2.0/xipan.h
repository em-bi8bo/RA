// 夹具是吸盘
class Xipan {
  public:
    Xipan(int pin);
    void cmdOn();
    void cmdOff();
    bool getState();
  private:
    int pin;
    bool state;
};
