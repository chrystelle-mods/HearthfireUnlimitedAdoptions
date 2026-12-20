# Hearthfire Unlimited Adoptions

SKSE plugin that removes Hearthfire's limit of two adopted children. Each child has their own home and bed. Player-owned
homes with child beds are detected, including homes added by mods, and the player selects one from a list.

Other mods can adopt children through the same system. They supply the child; this mod handles the homes.

## Requirements

- Skyrim Special Edition with Hearthfire. Built and tested on 1.7.104.
- SKSE64
- Address Library for SKSE Plugins
- UIExtensions

Incompatible with Hearthfire Multiple Adoptions, its Expanded version, and other mods that replace the same Hearthfire scripts.

## Papyrus API

Script: [`HearthfireUnlimitedAdoptions.psc`](data/Source/Scripts/HearthfireUnlimitedAdoptions.psc). All functions are global.
Functions in the script that are not listed here are internal and may change.

### Adopting a child

| Function | Description |
|---|---|
| `bool AdoptChild(Actor child)` | Opens the home list and adopts the child into the selected home. |
| `bool StartAdoption()` | Opens the home list and stores the selection. |
| `bool FinishAdoption(Actor child)` | Adopts the child into the home selected in `StartAdoption`. |

Use `AdoptChild` for a child who already exists:

```papyrus
If HearthfireUnlimitedAdoptions.AdoptChild(child)
	; adopted
EndIf
```

Use `StartAdoption` and `FinishAdoption` if the child should only be created once a home has been selected:

```papyrus
If HearthfireUnlimitedAdoptions.StartAdoption()
	Actor child = CreateChild() ; your function
	HearthfireUnlimitedAdoptions.FinishAdoption(child)
EndIf
```

- `AdoptChild` and `StartAdoption` wait until the player has closed the list.
- `StartAdoption` returns false if no home has a free child bed or the player closes the list without a selection. If no home
  has a free child bed, the player gets a notification.
- `FinishAdoption` returns false if the child is already adopted or the selected home has no free child bed anymore.
- `AdoptChild` returns false in all of these cases.
- On success the child is moved to the home, unless the player is in it, and the player gets a notification.
- A child created by script must be persistent: `PlaceAtMe` with `abForcePersist = True`.

### Moving a child or spouse

| Function | Description |
|---|---|
| `bool MoveChild(Actor child, Location home)` | Assigns an adopted child to another home. Returns false if the child is not adopted, already lives there, or the home is not free. |
| `bool MoveSpouse(Actor spouse, Location home)` | Moves the player's spouse. Does not move the children. Returns false if the spouse cannot live there. |

These functions do not open the list.

### Queries

A home is the `Location` of the house interior.

| Function | Description |
|---|---|
| `Actor[] GetChildren()` | All adopted children. |
| `Location GetChildHome(Actor child)` | The child's home, or None if the child is not adopted. |
| `ObjectReference GetChildBed(Actor child)` | The bed assigned to the child, or None. |
| `bool IsHomeFree(Location home)` | True if the player owns the home and it has a free child bed. |
| `bool CanSpouseLiveIn(Location home)` | True if the spouse can live there. A free child bed is not required. |

### Mod events

| Event | Sent when |
|---|---|
| `HUA_ChildAdopted` | A child was adopted, through dialogue or the API. |
| `HUA_ChildMoved` | A child was assigned to another home. |

The sender is the child. The string argument is the name of the home.

```papyrus
RegisterForModEvent("HUA_ChildAdopted", "OnChildAdopted")

Event OnChildAdopted(string eventName, string homeName, float unused, Form sender)
	Actor child = sender as Actor
	Location home = HearthfireUnlimitedAdoptions.GetChildHome(child)
EndEvent
```

### Optional dependency

```papyrus
If SKSE.GetPluginVersion("HearthfireUnlimitedAdoptions") > 0
	; installed
EndIf
```

## SKSE plugins

`HearthfireUnlimitedAdoptions.dll` exports three functions, available through `GetProcAddress`:

```cpp
// Writes up to a_max FormIDs to a_out and returns the number of adopted children. a_out may be null.
extern "C" std::uint32_t HUA_GetChildren(RE::FormID* a_out, std::uint32_t a_max);

// Returns the FormID of the child's home (a BGSLocation), or 0 if the child is not adopted.
extern "C" RE::FormID HUA_GetChildHome(RE::FormID a_child);

// Returns the FormID of the home (a BGSLocation) the player chose for the spouse, or 0 if none was chosen through this mod.
extern "C" RE::FormID HUA_GetSpouseHome();
```

## Building

`build.ps1` builds the DLL with Visual Studio 2022, CMake, Ninja and vcpkg, using CommonLibSSE-NG 8.4.0. The paths to the
tools, CommonLibSSE-NG and the output folder are set in `build.ps1` and `CMakeLists.txt`.

The Papyrus sources in `data/Source/Scripts` compile against the vanilla, SKSE and UIExtensions sources.
