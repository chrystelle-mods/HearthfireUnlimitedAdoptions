# Hearthfire Unlimited Adoptions — notes for agents

You are probably here because someone is building a mod that should adopt children through this one, or react to adoptions.
This file explains what this mod does and how another mod should talk to it. [`README.md`](README.md) has the full reference.

## What this mod does

1. **Adopts any number of children.** Every child has their own home and bed. The limit is the number of free child beds.
2. **Knows the homes.** It finds player-owned homes with child beds, including homes from mods, and lets the player pick one.
3. **Runs the children's routine, homecoming events, moves and the spouse's moves** on top of vanilla Hearthfire.

It is a native SKSE plugin (`HearthfireUnlimitedAdoptions.dll`) plus Papyrus scripts. There is no esp.

## The API

[`data/Source/Scripts/HearthfireUnlimitedAdoptions.psc`](data/Source/Scripts/HearthfireUnlimitedAdoptions.psc), all global
functions. The table lists the public ones; everything else in the script is internal.

| Need | Use |
|---|---|
| Is it installed? | `SKSE.GetPluginVersion("HearthfireUnlimitedAdoptions") > 0` |
| Adopt a child who exists | `AdoptChild(child)` |
| Adopt a child you create | `StartAdoption()`, create the child if it returns true, then `FinishAdoption(child)` |
| All adopted children | `GetChildren()` |
| Is this child adopted, and where do they live? | `GetChildHome(child)`, None if not adopted |
| A child's bed | `GetChildBed(child)` |
| Give a child another home | `MoveChild(child, home)` |
| Move the spouse | `MoveSpouse(spouse, home)`, check with `CanSpouseLiveIn(home)` |
| Does a home have a free child bed? | `IsHomeFree(home)` |
| React to an adoption or move | mod events `HUA_ChildAdopted`, `HUA_ChildMoved` (sender = child, string = name of the home) |
| From C++ | exports `HUA_GetChildren`, `HUA_GetChildHome`, `HUA_GetSpouseHome` (by `GetProcAddress`) |

```papyrus
Function GiveBabyAHome()
	if !HearthfireUnlimitedAdoptions.StartAdoption()
		return
	endIf
	Actor child = CreateChild()
	if HearthfireUnlimitedAdoptions.FinishAdoption(child)
		RemoveBaby()
	endIf
EndFunction
```

## Rules of thumb

- **Don't choose the home for an adoption.** Hand over the child and let this mod ask the player. Don't build your own list of
  homes, and don't call internal functions such as `AdoptInto` to skip the question.
- **Check the return value.** False means the child wasn't adopted: no free child bed, or the player closed the list. Don't
  remove or create anything permanently before you know.
- **Don't add your own messages or move the child.** This mod tells the player when no bed is free and where the child
  lives now, and it moves the child there.
- **These calls wait for the player.** `AdoptChild` and `StartAdoption` return when the list is closed. Close your own menus first.
- **Create children as persistent references** (`PlaceAtMe` with `abForcePersist = True`). A created child
  who is no longer in memory is treated as removed, and their bed becomes free.
- **Don't use vanilla's adoption script** (`BYOHRelationshipAdoptionScript.AdoptChild`, `numChildrenAdopted`, the `Child1` and
  `Child2` aliases) when this mod is installed. It knows two children at most, and this mod changes who is in the aliases.
- **To remove a child, disable and delete the reference.** This mod notices and frees the bed.
- **Don't cache children or homes.** Ask `GetChildren` and `GetChildHome` when you need them.

Calling `HearthfireUnlimitedAdoptions.*` needs its source to compile, but not the mod at runtime as long as you check
`SKSE.GetPluginVersion` first.

## Working on this mod

- `src/Homes.cpp`: finds homes, free beds, the dialogue lines that depend on them. `src/Children.cpp`: the list of children,
  routine, homecoming events, co-save. `src/Dialogue.cpp`: child names, conditions and dialogue hooks.
- `data/Source/Scripts`: the API script and 22 replaced vanilla scripts. Keep the Unofficial Patch's fixes in those.
- `data/Seq/HearthFires.seq`: corrected copy of the vanilla file, whose FormIDs point to the wrong plugin.
- Changing the saved data of a child (`Child` in `src/Children.cpp`) needs a new record version that still reads the old ones.
- Keep `README.md` and this file in step with the API.
