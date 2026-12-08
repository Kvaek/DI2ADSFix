#pragma once

#include "SDK/CoreUObject_classes.hpp"

namespace AimScale {
inline bool IsLive(const SDK::UObject *object) {
  constexpr auto destroyed =
      static_cast<unsigned>(SDK::EObjectFlags::BeginDestroyed) |
      static_cast<unsigned>(SDK::EObjectFlags::FinishDestroyed);
  return object && (static_cast<unsigned>(object->Flags) & destroyed) == 0;
}

template <class T> struct ObjectIdentity {
  int index;
  const T *address;

  explicit ObjectIdentity(T *object) : index(object->Index), address(object) {}

  T *Get() const {
    auto *current = SDK::UObject::GObjects->GetByIndex(index);
    return current == address && IsLive(current) ? static_cast<T *>(current)
                                                 : nullptr;
  }
};

inline SDK::UFunction *Resolve(const char *type, const char *name) {
  auto *objectClass = SDK::UObject::FindClassFast(type);
  return objectClass ? objectClass->GetFunction(type, name) : nullptr;
}

} // namespace AimScale
