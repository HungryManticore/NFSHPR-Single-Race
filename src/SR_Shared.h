// Shared between the Single Race helper core (NFSHPR_SingleRace.cpp) and its conditions overlay (SR_Overlay.cpp).
#pragma once
#include <windows.h>
#include <stdint.h>
#include "SR_Grid.h"

// Time of day presets (start hours as in NFSHPR Event Randomizer's preset buttons) and weather.
// v65: Random is a choice of the menu and the ini only (one past the real values); the helper rolls a real value at
// every launch, and everything that applies conditions uses EventConditions(), never the raw choice.
enum TimeOfDay { kDawn, kMorning, kNoon, kAfternoon, kSunset, kNight, kTimeCount, kTimeRandom = kTimeCount, kTimeChoiceCount };
enum Weather { kDry, kWet, kRain, kStorm, kStormRain, kWeatherCount, kWeatherRandom = kWeatherCount, kWeatherChoiceCount };  // v59: Storm = no rain, Storm + Rain
// v66: the hours that pass during a race: none, 2, 6, 12 (v36-v64 had Off / On; On = Normal)
enum TimeProgression { kProgressOff, kProgressSlow, kProgressNormal, kProgressFast, kProgressCount };
// Event mode chosen in the overlay: the picker lists each route once (its Race), and the helper launches
// the route's Race, racer-side Hot Pursuit or (v29) cop-side Hot Pursuit.
enum EventMode { kModeRace, kModeHotPursuit, kModeCopPursuit, kEventModeCount };
// Weapons for Single Race Hot Pursuit events.
enum WeaponsMode { kWeaponsClassic, kWeaponsCustom, kWeaponsModeCount };
// AI difficulty for Single Race events: balancing and toughness sets taken from career events.
enum Difficulty { kEasy, kMedium, kHard, kDifficultyCount };
// The 8 weapons, in menu order: racers first, then cops.
enum Weapon { kRacerSpikeStrip, kRacerEMP, kJammer, kTurbo, kCopSpikeStrip, kCopEMP, kRoadBlock, kHelicopter, kWeaponCount };
const int kMaxCharges = 9;  // v67 (was 5); the career goes up to 12 for the player

struct Conditions {
    int eventMode; // EventMode
    int time;      // TimeOfDay, or kTimeRandom
    int weather;   // Weather, or kWeatherRandom
    int weaponsMode;              // WeaponsMode
    int charges[kWeaponCount];    // Custom: 0..kMaxCharges per weapon
    int menuKey;   // virtual-key code that opens the overlay (ini [Overlay] Key)
    int fontSize;  // 0 = automatic
    int difficulty;  // Difficulty
    // AI count (v24), kept separately per mode (ini [Race] Racers, [HotPursuit] Racers / Cops)
    int raceRacers;  // Race: AI racers, kRaceRacersMin..kRaceRacersMax
    int hpRacers;    // Hot Pursuit: AI racers, kHpMin..kHpRacersMax
    int hpCops;      // Hot Pursuit: cops, kHpMin..kHpCopsMax; hpRacers + hpCops <= kMaxAI
    int copRacers;   // Cop Hot Pursuit (v29, ini [CopHotPursuit] Racers): AI racers, kCopRacersMin..kCopRacersMax
    int timeProgression;  // TimeProgression (v36; v65: speeds), ini [Conditions] TimeProgression=Off|Slow|Normal|Fast
    int weaponLevel;      // v37, ini [Weapons] Level: kWeaponLevelMin..kWeaponLevelMax, for every weapon of every competitor
    int traffic;          // v46, ini [Traffic] Density: kTrafficEventDefault (key empty) or a level kTrafficLevelMin..kTrafficLevelMax
    int hpParked;         // v56, ini [HotPursuit] ParkedCops: cops that wait parked along the route, 0..hpCops
    int grid;             // v62, ini [Event] Grid: GridMode
    GridCar gridCars[kGridSideCount][kGridSlots];  // v62, ini [CustomRacers] / [CustomCops]; used up to the AI count
};
// Traffic density (v46; v47: levels 0-5): level n = n * 100 %. Above 500 % the game drops and re-adds traffic cars
// in view (seen at 999 %); 1000 % crashed it at launch.
const int kTrafficEventDefault = -1, kTrafficLevelMin = 0, kTrafficLevelMax = 5, kTrafficPercentMax = 500;
inline int TrafficLevelPercent(int level) { return (level > kTrafficLevelMax ? kTrafficLevelMax : level) * 100; }
// the level shown for an ini percentage (a hand-typed value in between goes to the nearest level)
inline int TrafficPercentLevel(int pct) {
    if (pct < 0) return kTrafficEventDefault;
    int n = (pct + 50) / 100;
    return n > kTrafficLevelMax ? kTrafficLevelMax : n;
}
// Weapon level (v37): the game's 3 upgrade levels; written into the Single Race weapon sets as Cop/RacerWeaponLevel.
const int kWeaponLevelMin = 1, kWeaponLevelMax = 3, kDefaultWeaponLevel = 1;
// AI count limits: 8 cars in an event (the player + 7). The Hot Pursuit events hold 6 racers and 6 cops.
const int kMaxAI = 7, kRaceRacersMin = 1, kRaceRacersMax = 7, kHpMin = 1, kHpRacersMax = 6, kHpCopsMax = 6;
const int kDefaultRaceRacers = 7, kDefaultHpRacers = 3, kDefaultHpCops = 4;
// Cop Hot Pursuit: the player is the only cop; the events hold 7 AI racers.
const int kCopRacersMin = 1, kCopRacersMax = 7, kDefaultCopRacers = 7;

extern const char* const kEventModeNames[kEventModeCount];   // "Race", "HotPursuit", "CopHotPursuit" (ini values)
extern const char* const kEventModeLabels[kEventModeCount];  // "Race", "Hot Pursuit (Racer)", "Hot Pursuit (Cop)" (menu text)
extern const char* const kGridModeNames[kGridModeCount];     // "Random", "Custom" (ini values and menu text)
extern const char* const kTimeNames[kTimeChoiceCount];      // "Dawn", ... "Random" (ini values and menu text)
extern const char* const kWeatherNames[kWeatherChoiceCount];  // "Dry", "Wet", "Rain", "Storm", "Storm+Rain", "Random" (ini values)
extern const char* const kWeatherLabels[kWeatherChoiceCount]; // "Dry", "Wet roads", "Rain", "Storm", "Storm + Rain", "Random" (menu text)
extern const char* const kProgressNames[kProgressCount];  // "Off", "Slow", "Normal", "Fast" (ini values and menu text)
extern const float kTimeHours[kTimeCount];
extern const char* const kWeaponsModeNames[kWeaponsModeCount];  // "Classic", "Custom" (ini values)
extern const char* const kWeaponKeys[kWeaponCount];    // ini keys
extern const char* const kWeaponLabels[kWeaponCount];  // menu text
extern const int kClassicCharges[kWeaponCount];        // Classic Hot Pursuit
extern const char* const kDifficultyNames[kDifficultyCount];  // "Easy", "Medium", "Hard" (ini values and menu text)

Conditions SR_GetConditions();
void SR_SetConditions(const Conditions& c);  // also writes the ini
bool SR_PickerVisible();                      // the Single Race event picker is on screen
void SR_RequestMenu();  // sr_info.lua asked for Race Settings (picker footer prompt, v34); opened on the next frame
void SR_Log(const char* fmt, ...);

void Overlay_Start();  // called once the game code is verified and the game hooks are in
