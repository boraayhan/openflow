// Author: Bora Ayhan
// Not my finest code work, I cooked this up alongside my morning coffee. I just needed this to work for me lol
// Licensed under a BORA License -> Do not use this unless you're Bora and are willing to deal with the headache

#include <Arduino.h>
#include <LiquidCrystal.h>
#include "Relay.h"
#include "MAX6675.h"

enum StepMode
{
  RISE,
  HOLD,
  STOP
};

struct ReflowStep
{
  double tempCelsius;
  unsigned long timeSeconds;
  StepMode mode;
  char stage[4];
};

ReflowStep steps[] = {
    // Temp (deg C), time (sec). Uses a custom profile: https://www.johansontechnology.com/docs/3177/johanson-reflow-profile_0ixNOve.pdf
    {200, 0, RISE, "PRH"},  // Preheat / Soak
    {200, 60, RISE, "SOA"}, // Warm up board
    {240, 0, RISE, "RFW"},  // Reach reflow temp, subtracted 20 for thermocouple control delay (completely pulled out of my ass)
    {240, 20, HOLD, "HLD"}, // Reflow, subtracted 20 for thermocouple control delay (also completely pulled out of my ass)
    {0, 0, STOP, "END"}     // Cooldown, end of program
};

int thermoDO = 4;
int thermoCS = 5;
int thermoCLK = 6;

MAX6675 thermocouple(thermoCLK, thermoCS, thermoDO);

Relay power(7, false);

// rs, enab, d4, d5, d6, d7
LiquidCrystal lcd(8, 9, 10, 11, 12, 13);

const int upPin = A0;
const int downPin = A1;
const int setPin = A2;

enum Screen
{
  HOME,
  MODES,
  TEMPERATURE,
  STARTING,
  RUNNING,
  COOLDOWN,
  FAULT
};

Screen screen = HOME;
bool targetMode = false;
int selectedTemp = 255;
int stepIndex = 0;
unsigned long stepStart = 0;
unsigned long lastReading = 0;

void showHome()
{
  lcd.clear();
  lcd.print("   OpenSolder   ");
  lcd.setCursor(0, 1);
  lcd.print(" Click to Start");
}

void showModes()
{
  lcd.clear();
  lcd.print("  Select Mode   ");
  lcd.setCursor(0, 1);
  if (targetMode)
  {
    lcd.print(" Reflow  >Target");
  }
  else
  {
    lcd.print(">Reflow   Target");
  }
}

void printTemp(int degrees)
{
  if (degrees < 100) lcd.print(" ");
  if (degrees < 10) lcd.print(" ");
  lcd.print(degrees);
  lcd.print("C");
}

void showTemperature(int target)
{
  lcd.clear();
  lcd.print("  Set Max Temp  ");
  lcd.setCursor(0, 1);
  lcd.print(" <  ");
  printTemp(target);
  lcd.print(" >  SET ");
}

void showStatus(int current, int target)
{
  lcd.setCursor(0, 0);
  if (power.getState())
  {
    lcd.print("ON     ");
  }
  else
  {
    lcd.print("OFF    ");
  }

  lcd.print("State:");
  if (screen == COOLDOWN)
  {
    lcd.print("CLD");
  }
  else if (targetMode)
  {
    lcd.print("TGT");
  }
  else
  {
    lcd.print(steps[stepIndex].stage);
  }

  lcd.setCursor(0, 1);
  lcd.print("       ");
  printTemp(current);
  lcd.print("/");
  printTemp(target);
}

void startRun()
{
  stepIndex = 0;
  screen = STARTING;
  stepStart = millis();
  lcd.clear();
  lcd.print("Starting in 5s");
  lcd.setCursor(0, 1);
  lcd.print("SET to cancel");
}

void updateOven()
{
  float current = thermocouple.readCelsius();
  if (isnan(current) || current > 999)
  {
    power.turnOff();
    screen = FAULT;
    lcd.clear();
    lcd.print("err");
    lcd.setCursor(0, 1);
    lcd.print("SET to return");
    return;
  }

  int target = 0;
  if (screen == COOLDOWN)
  {
    power.turnOff();
  }
  else if (targetMode)
  {
    if (current < selectedTemp)
    {
      target = selectedTemp;
      power.turnOn();
    }
    else
    {
      power.turnOff();
      screen = COOLDOWN;
    }
  }
  else
  {
    ReflowStep step = steps[stepIndex];

    // Advance past any rise targets already reached.
    while (step.mode == RISE && current >= step.tempCelsius)
    {
      stepIndex++;
      step = steps[stepIndex];
      stepStart = millis();
    }

    if (step.mode == HOLD && millis() - stepStart >= step.timeSeconds * 1000UL)
    {
      stepIndex++;
      step = steps[stepIndex];
    }

    target = step.tempCelsius;
    if (step.mode == STOP)
    {
      power.turnOff();
      screen = COOLDOWN;
    }
    else if (step.mode == RISE)
    {
      power.turnOn();
    }
    else if (step.mode == HOLD)
    {
      if (current > target + 2)
      {
        power.turnOff();
      }
      if (current < target - 2)
      {
        power.turnOn();
      }
    }
  }

  showStatus(current, target);
  Serial.print("Current Temp (C): ");
  Serial.print(current);
  Serial.print(", Target: ");
  Serial.println(target);
}

void handleButton(bool up, bool down, bool set)
{
  if (screen == HOME)
  {
    if (set)
    {
      targetMode = false;
      screen = MODES;
      showModes();
    }
  }
  else if (screen == MODES)
  {
    if (up || down)
    {
      targetMode = !targetMode;
      showModes();
    }
    else if (targetMode)
    {
      screen = TEMPERATURE;
      showTemperature(selectedTemp);
    }
    else
    {
      startRun();
    }
  }
  else if (screen == TEMPERATURE)
  {
    if (set)
    {
      startRun();
    }
    else
    {
      if (down && selectedTemp > 5)
      {
        selectedTemp -= 5;
      }
      if (up && selectedTemp < 255)
      {
        selectedTemp += 5;
      }
      showTemperature(selectedTemp);
    }
  }
  else if (set)
  {
    power.turnOff();
    screen = HOME;
    showHome();
  }
}

void setup()
{
  Serial.begin(115200);
  power.begin();
  power.turnOff();
  pinMode(upPin, INPUT_PULLUP);
  pinMode(downPin, INPUT_PULLUP);
  pinMode(setPin, INPUT_PULLUP);
  lcd.begin(16, 2);
  showHome();
}

void loop()
{
  // a safe programmer could add safety disables here (not me, on this janky mcgyver project)
  static bool held = false;
  bool up = digitalRead(upPin) == LOW;
  bool down = digitalRead(downPin) == LOW;
  bool set = digitalRead(setPin) == LOW;

  bool pressed = up || down || set;
  if (pressed != held)
  {
    delay(25);
    held = pressed;
    if (pressed)
    {
      handleButton(up, down, set);
    }
  }

  if (screen == STARTING && millis() - stepStart >= 5000)
  {
    screen = RUNNING;
    stepStart = millis();
  }

  if (screen == RUNNING || screen == COOLDOWN)
  {
    if (millis() - lastReading >= 500)
    {
      lastReading = millis();
      updateOven();
    }
  }
}
