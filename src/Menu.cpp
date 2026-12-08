#include "Menu.hpp"
#include "Config.hpp"
#include "Logger.hpp"
#include "Unreal.hpp"

#include "SDK/DSFramework_parameters.hpp"
#include "SDK/DeadIsland_classes.hpp"
#include "SDK/DeadIsland_parameters.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>

namespace AimScale::Menu {
namespace {
SDK::UFunction *sliderChanged = nullptr;
SDK::UFunction *menuEntered = nullptr;
SDK::UFunction *menuCommand = nullptr;
SDK::UFunction *getSliderValue = nullptr;

std::chrono::steady_clock::time_point nextSliderLookup{};
std::chrono::steady_clock::time_point sliderLookupDeadline{};
bool menuTextUpdated = false;

std::chrono::steady_clock::time_point nextMenuLookup{};
bool menuDescriptionDirty = false;

bool IsGameFovOption(const SDK::UOptionsEntryMenuFloat &entry) {
  const auto name = entry.EntryName.ToString();
  return _stricmp(name.c_str(), "FOV") == 0 ||
         _stricmp(name.c_str(), "FieldOfView") == 0 ||
         (entry.EntryDisplayText.TextData &&
          _stricmp(entry.EntryDisplayText.ToString().c_str(),
                   "FIELD OF VIEW") == 0);
}

const SDK::UDIPresentationProxySlider *MenuSliderProxy(SDK::UObject *object,
                                                       bool gameFov = false) {
  auto *sliderClass = SDK::UDIPresentationProxySlider::StaticClass();
  auto *entryClass = SDK::UOptionsEntryMenuFloat::StaticClass();
  if (!object || !sliderClass || !entryClass || !object->IsA(sliderClass))
    return nullptr;
  auto *owner = object->Outer;
  if (!owner || !owner->IsA(entryClass))
    return nullptr;
  const auto *entry = static_cast<const SDK::UOptionsEntryMenuFloat *>(owner);
  const bool matches = gameFov
                           ? IsGameFovOption(*entry)
                           : entry->EntryName.ToString() == "ADSSensitivity";
  if (!matches || entry->PresentationProxy != object)
    return nullptr;
  return static_cast<const SDK::UDIPresentationProxySlider *>(object);
}

void UpdateFovTooltip(const SDK::UDIPresentationProxySlider &slider,
                      float menuDegrees, bool fromInput = false) {
  if (!(menuDegrees > 0.0f && menuDegrees < 180.0f))
    return;

  const HWND window = GetForegroundWindow();
  DWORD owner = 0;
  RECT rect{};
  if (!window || !GetWindowThreadProcessId(window, &owner) ||
      owner != GetCurrentProcessId() || !GetClientRect(window, &rect) ||
      rect.right <= rect.left || rect.bottom <= rect.top)
    return;

  const float aspect = static_cast<float>(rect.right - rect.left) /
                       static_cast<float>(rect.bottom - rect.top);
  constexpr float halfRadians = std::numbers::pi_v<float> / 360.0f;
  const float estimate =
      std::atan(std::tan(menuDegrees * halfRadians) * aspect / (16.0f / 9.0f)) /
      halfRadians;
  if (!(estimate > 0.0f && estimate < 180.0f))
    return;

  auto *tooltip = slider.TooltipEvent;
  auto *focusTooltip = slider.TooltipEventCopyForFocus;
  if (!IsLive(tooltip) && !IsLive(focusTooltip))
    return;

  const int degrees =
      std::clamp(static_cast<int>(std::lround(estimate)), 1, 179);
  static std::array<SDK::FText, 180> descriptions{};
  auto &description = descriptions[degrees];
  if (!description.TextData) {
    const auto message = std::format(
        L"Horizontal hipfire FOV: {} degrees (viewport estimate).", degrees);
    description = SDK::UKismetTextLibrary::Conv_StringToText(
        SDK::FString(message.c_str()));
    if (!description.TextData)
      return;
  }
  static const auto property =
      SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"ToolTip"));
  static auto *setText = Resolve("GFxTextfield", "SetText");
  static auto *isFocused = Resolve("GFxMenuComponent", "IsFocused");
  bool changed = false;
  bool refreshed = false;
  const auto update = [&](SDK::UGFxMenuComponentEventShowTooltip *event) {
    if (!IsLive(event) || event->Outer != &slider)
      return;

    if (event->ToolTip.TextData != description.TextData) {
      SDK::UKismetSystemLibrary::SetTextPropertyByName(event, property,
                                                       description);
      changed = true;
    }

    auto *handler = slider.CachedMenuComponentEventHandler;
    auto *component = event->MenuComponent;
    auto *element = event->TooltipElement;
    if (!fromInput || refreshed || !setText || !isFocused || !IsLive(handler) ||
        !IsLive(component) || handler->MenuComponent != component ||
        !IsLive(element) || !IsLive(element->MenuTextfield))
      return;

    SDK::Params::GFxMenuComponent_IsFocused focused{};
    component->ProcessEvent(isFocused, &focused);
    if (!focused.ReturnValue)
      return;
    SDK::Params::GFxTextfield_SetText text{};
    text.Text = description;
    element->MenuTextfield->ProcessEvent(setText, &text);
    refreshed = true;
  };
  update(focusTooltip);
  if (focusTooltip != tooltip)
    update(tooltip);
  if (changed)
    Logger::Debug(
        std::format("FOV tooltip viewport estimate: {} degrees.", degrees));
}
std::optional<float>
SliderDisplayValue(const SDK::FSliderDisplaySettings &range, float rawValue) {
  if (!std::isfinite(rawValue) || !(range.Maximum > range.Minimum))
    return std::nullopt;
  const float raw = std::clamp(rawValue, range.Minimum, range.Maximum);
  return range.bUseActualValuesForDisplay
             ? raw
             : std::lerp(range.DisplayMinimum, range.DisplayMaximum,
                         (raw - range.Minimum) /
                             (range.Maximum - range.Minimum));
}
void ReadMenuSlider(SDK::UObject *object, const void *params,
                    Config &settings) {
  if (!params)
    return;
  const auto *slider = MenuSliderProxy(object);
  if (!slider)
    return;
  const auto *change = static_cast<
      const SDK::Params::DIPresentationProxySlider_OnSliderGFxMenuObjectChanged
          *>(params);
  const auto displayed =
      SliderDisplayValue(slider->DisplaySettings, change->NewValue);
  if (!displayed || !std::isfinite(*displayed) || *displayed <= 0.0f)
    return;
  settings.SetMenuMultiplier(*displayed);
  Logger::Info(std::format(
      "Controls ADS Sensitivity set multiplier to {:.3f} (raw {:.3f}).",
      *displayed, change->NewValue));
}
SDK::UOptionsEntryMenuFloat *FindADSOption(SDK::UOptionsEntryGroup *group) {
  auto *groupClass = SDK::UOptionsEntryGroup::StaticClass();
  auto *entryClass = SDK::UOptionsEntryMenuFloat::StaticClass();
  if (!group || !groupClass || !entryClass)
    return nullptr;
  for (auto *entry : group->Entries) {
    if (!entry)
      continue;
    if (entry->IsA(entryClass) &&
        entry->EntryName.ToString() == "ADSSensitivity")
      return static_cast<SDK::UOptionsEntryMenuFloat *>(entry);
    if (entry->IsA(groupClass)) {
      if (auto *found =
              FindADSOption(static_cast<SDK::UOptionsEntryGroup *>(entry)))
        return found;
    }
  }
  return nullptr;
}

SDK::UOptionsCollectionData *FindGeneralOptions() {
  auto *collectionClass = SDK::UOptionsCollectionData::StaticClass();
  if (!collectionClass)
    return nullptr;
  auto &objects = SDK::UObject::GObjects;
  for (int index = 0; index < objects->Num(); ++index) {
    auto *object = objects->GetByIndex(index);
    if (object && object->Class == collectionClass &&
        object->GetName() == "DA_OptionsCollectionData_GeneralOptions") {
      return static_cast<SDK::UOptionsCollectionData *>(object);
    }
  }
  return nullptr;
}
void UpdateMenuText(bool screenEntered, const Config &settings) {
  if (menuTextUpdated)
    return;
  const auto now = std::chrono::steady_clock::now();
  if (!screenEntered && now < nextMenuLookup)
    return;
  nextMenuLookup = now + std::chrono::seconds(1);

  auto *collection = FindGeneralOptions();
  if (!collection)
    return;

  auto *entry = FindADSOption(collection->RootEntry);
  auto *sliderClass = SDK::UDIPresentationProxySlider::StaticClass();
  if (!entry || !sliderClass || !entry->PresentationProxy ||
      !entry->PresentationProxy->IsA(sliderClass))
    return;

  auto *slider =
      static_cast<SDK::UDIPresentationProxySlider *>(entry->PresentationProxy);
  auto &range = slider->DisplaySettings;
  const float minimum =
      range.bUseActualValuesForDisplay ? range.Minimum : range.DisplayMinimum;
  const float maximum =
      range.bUseActualValuesForDisplay ? range.Maximum : range.DisplayMaximum;
  const bool defaultSet = std::isfinite(minimum) && std::isfinite(maximum) &&
                          range.Maximum > range.Minimum && maximum > minimum &&
                          Config::defaultMultiplier >= minimum &&
                          Config::defaultMultiplier <= maximum;
  if (defaultSet) {
    const float fraction =
        (Config::defaultMultiplier - minimum) / (maximum - minimum);
    const float rawDefault = std::lerp(range.Minimum, range.Maximum, fraction);
    range.DefaultValue = rawDefault;
    entry->FloatValue.Value = rawDefault;
  }
  const auto label = SDK::UKismetTextLibrary::Conv_StringToText(
      SDK::FString(L"ADS MULTIPLIER [MOD]"));
  const auto description = SDK::UKismetTextLibrary::Conv_StringToText(
      SDK::FString(settings.smoothADS
                       ? L"DI2AimScale adjusts mouse sensitivity while aiming. "
                         L"1.0 matches hipfire, 0.5 halves it. Sensitivity "
                         L"eases in and out with the weapon's zoom."
                       : L"DI2AimScale adjusts mouse sensitivity while aiming. "
                         L"1.0 matches hipfire, 0.5 halves it. Sensitivity "
                         L"changes immediately when you aim or release."));
  if (!label.TextData || !description.TextData)
    return;

  const auto labelProperty = SDK::UKismetStringLibrary::Conv_StringToName(
      SDK::FString(L"EntryDisplayText"));
  const auto tooltipProperty =
      SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"ToolTip"));
  SDK::UKismetSystemLibrary::SetTextPropertyByName(entry, labelProperty, label);
  if (slider->TooltipEvent)
    SDK::UKismetSystemLibrary::SetTextPropertyByName(
        slider->TooltipEvent, tooltipProperty, description);
  if (slider->TooltipEventCopyForFocus &&
      slider->TooltipEventCopyForFocus != slider->TooltipEvent)
    SDK::UKismetSystemLibrary::SetTextPropertyByName(
        slider->TooltipEventCopyForFocus, tooltipProperty, description);

  const bool labelSet = entry->EntryDisplayText.TextData == label.TextData;
  const bool tooltipSet =
      slider->TooltipEvent &&
      slider->TooltipEvent->ToolTip.TextData == description.TextData;
  Logger::Info(std::format("ADS Controls option definition updated. Label: {}, "
                           "description: {}, default 1.0: {}.",
                           labelSet, tooltipSet, defaultSet));
  menuTextUpdated = true;
}
void InitializeFovTooltip(bool menuEnteredEvent) {
  if (!getSliderValue || !sliderChanged)
    return;
  const auto now = std::chrono::steady_clock::now();
  if (menuEnteredEvent) {
    sliderLookupDeadline = now + std::chrono::seconds(2);
    nextSliderLookup = now + std::chrono::milliseconds(50);
  }
  if (now >= sliderLookupDeadline || now < nextSliderLookup)
    return;
  nextSliderLookup = now + std::chrono::milliseconds(200);

  auto *widgetClass = SDK::UGFxMenuSlider::StaticClass();
  if (!widgetClass)
    return;
  auto &objects = SDK::UObject::GObjects;
  for (int index = objects->Num() - 1; index >= 0; --index) {
    auto *object = objects->GetByIndex(index);
    if (!IsLive(object) || object->Class != widgetClass)
      continue;
    auto *widget = static_cast<SDK::UGFxMenuSlider *>(object);
    for (const auto &callback : widget->OnValueChanged.InvocationList) {
      if (!(callback.FunctionName == sliderChanged->Name))
        continue;
      auto *boundProxy = callback.Object.Get();
      const auto *fov =
          IsLive(boundProxy) ? MenuSliderProxy(boundProxy, true) : nullptr;
      if (!fov)
        continue;
      SDK::Params::GFxMenuSlider_GetValue current{};
      widget->ProcessEvent(getSliderValue, &current);
      if (const auto displayed =
              SliderDisplayValue(fov->DisplaySettings, current.ReturnValue)) {
        UpdateFovTooltip(*fov, *displayed);
        sliderLookupDeadline = {};
        return;
      }
    }
  }
}
} // namespace

void ResolveFunctions() {
  sliderChanged =
      Resolve("DIPresentationProxySlider", "OnSliderGFxMenuObjectChanged");
  menuEntered = Resolve("MenuScreen", "BlueprintEnterScreen");
  menuCommand = Resolve("MenuScreen", "OnFsCommand");
  getSliderValue = Resolve("GFxMenuSlider", "GetValue");
}

void InvalidateDescription() { menuDescriptionDirty = true; }

bool HandleEvent(SDK::UObject *object, SDK::UFunction *function, void *params,
                 Config &settings) {
  const bool menuEvent = function == menuEntered || function == menuCommand;
  if (menuEvent && menuDescriptionDirty) {
    menuTextUpdated = false;
    menuDescriptionDirty = false;
  }
  const bool sliderEvent = function == sliderChanged;
  UpdateMenuText(menuEvent || sliderEvent, settings);
  if (sliderEvent)
    ReadMenuSlider(object, params, settings);
  else
    InitializeFovTooltip(function == menuEntered);
  return sliderEvent;
}

void AfterEvent(SDK::UObject *object, SDK::UFunction *function,
                const void *params) {
  if (function != sliderChanged || !params || !IsLive(object))
    return;
  const auto *slider = MenuSliderProxy(object, true);
  if (!slider)
    return;
  const auto *change = static_cast<
      const SDK::Params::DIPresentationProxySlider_OnSliderGFxMenuObjectChanged
          *>(params);
  if (const auto displayed =
          SliderDisplayValue(slider->DisplaySettings, change->NewValue)) {
    sliderLookupDeadline = {};
    UpdateFovTooltip(*slider, *displayed, true);
  }
}
} // namespace AimScale::Menu
