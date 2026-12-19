#pragma once

// The settings page in SKSE Menu Framework (Nexus 120352), when that mod is installed. Optional: the functions its
// DLL exports are found by name, so nothing of it is needed to build or to run. The rows are Settings.h Items().
namespace AnimationInjector::SettingsMenu {
void Register();          // kDataLoaded
void ApplyPressTiming();  // the press times of the settings, given to the input code (main thread)
}
