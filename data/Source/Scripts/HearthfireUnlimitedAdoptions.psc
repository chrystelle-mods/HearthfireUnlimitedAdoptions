Scriptname HearthfireUnlimitedAdoptions Hidden

bool Function AdoptChild(Actor child) global
	If !child || GetChildHome(child)
		Return False
	EndIf
	Return StartAdoption() && FinishAdoption(child)
EndFunction

bool Function StartAdoption() global
	If GetHomeEntries().Length == 0
		Debug.Notification(GetText("$HUA_NoFreeBed", "", ""))
		Return False
	EndIf
	Location home = PickHome(GetHomeEntries())
	SetChosenHome(home)
	Return home != None
EndFunction

bool Function FinishAdoption(Actor child) global
	Location home = GetChosenHome()
	int tries = 0
	While child && !child.Is3DLoaded() && tries < 20
		Utility.Wait(0.1)
		tries += 1
	EndWhile
	If !AdoptInto(child, home)
		Return False
	EndIf
	If Game.GetPlayer().GetCurrentLocation() != home
		child.MoveTo(GetHomeMarker(home))
	EndIf
	child.EvaluatePackage()
	Debug.Notification(GetText("$HUA_IsLivingAt", child.GetDisplayName(), home.GetName()))
	Return True
EndFunction

bool Function MoveChild(Actor child, Location home) global native

bool Function MoveSpouse(Actor spouse, Location home) global
	If !spouse || !CanSpouseLiveIn(home)
		Return False
	EndIf
	KeepSpouseApart(GetAdoption())
	RelationshipMarriageSpouseHouseScript marriage = Game.GetFormFromFile(0x21382, "Skyrim.esm") as RelationshipMarriageSpouseHouseScript
	SetSpouseHome(home)
	marriage.MoveSpouse(spouse, marriage.TranslateHouseIntToAlias(GetHomeNumber(home)))
	If !spouse.Is3DLoaded()
		spouse.MoveTo(GetHomeMarker(home))
	EndIf
	spouse.EvaluatePackage()
	Return True
EndFunction
bool Function CanSpouseLiveIn(Location home) global native

bool Function IsHomeFree(Location home) global native
Location Function GetChildHome(Actor child) global native
ObjectReference Function GetChildBed(Actor child) global native
Actor[] Function GetChildren() global native

string Function GetText(string textKey, string first, string second) global native
string[] Function GetHomeEntries() global native
string[] Function GetNewHomeEntries(Actor child) global native
Location Function GetHomeLocation(int index) global native
ObjectReference Function GetHomeMarker(Location home) global native
ObjectReference Function GetHomeChest(Location home) global native
Location Function GetHomeSurroundings(Location home) global native
int Function GetHomeNumber(Location home) global native
Location Function GetVanillaHome(int number) global native
Function SetChosenHome(Location home) global native
Function SetOrphanHome(Location home) global native
Location Function GetOrphanHome() global native
Location Function GetChosenHome() global native
Function AddChild(Actor child, Location home) global native
string[] Function GetSpouseHomeEntries() global native
Function SetSpouseHome(Location home) global native
Function EndConversation() global native
Function RejoinFamily() global native

BYOHRelationshipAdoptionScript Function GetAdoption() global
	Return Game.GetFormFromFile(0x42B4, "HearthFires.esm") as BYOHRelationshipAdoptionScript
EndFunction

Location Function PickHome(string[] homes) global
	If homes.Length == 0
		Return None
	EndIf
	UIExtensions.InitMenu("UIListMenu")
	UIExtensions.SetMenuPropertyStringA("UIListMenu", "appendEntries", homes)
	If UIExtensions.OpenMenu("UIListMenu") != 1
		Return None
	EndIf
	Return GetHomeLocation(UIExtensions.GetMenuResultInt("UIListMenu"))
EndFunction

Function ChooseHome() global
	Location home = PickHome(GetHomeEntries())
	SetChosenHome(home)
	If !home
		EndConversation()
	EndIf
EndFunction

Function ChooseOrphanHome() global
	SetOrphanHome(PickHome(GetHomeEntries()))
EndFunction

Function ChooseNewHome(Actor child) global
	Location home = PickHome(GetNewHomeEntries(child))
	If !home || !MoveChild(child, home)
		EndConversation()
	EndIf
EndFunction

Function ChooseSpouseHome(Actor spouse) global
	Location home = PickHome(GetSpouseHomeEntries())
	If !home || !MoveSpouse(spouse, home)
		EndConversation()
	EndIf
EndFunction

Function KeepSpouseApart(BYOHRelationshipAdoptionScript adoption) global
	adoption.FirstMoveWithSpouse = False
	adoption.AllowSpouseToMove = True
EndFunction

Function Adopt(Actor child) global
	Faction adoptable = Game.GetFormFromFile(0x4290, "HearthFires.esm") as Faction
	int rank = child.GetFactionRank(adoptable)
	Location home
	If rank == 10 || rank == 12
		home = GetOrphanHome()
	Else
		home = GetChosenHome()
	EndIf
	If !AdoptInto(child, home)
		home = PickHome(GetHomeEntries())
		If home
			AdoptInto(child, home)
		EndIf
	EndIf
EndFunction

bool Function AdoptInto(Actor child, Location home) global
	If !child || GetChildHome(child) || !IsHomeFree(home)
		Return False
	EndIf
	BYOHRelationshipAdoptionScript adoption = GetAdoption()
	(adoption as Quest).SetStage(10)
	KeepSpouseApart(adoption)
	MoveIn(child, home, adoption)
	Return True
EndFunction

Function MoveIn(Actor child, Location home, BYOHRelationshipAdoptionScript adoption) global
	child.BlockActivation(True)
	Faction crimeFaction = child.GetCrimeFaction()
	child.RemoveFromAllFactions()
	child.SetCrimeFaction(crimeFaction)
	adoption.StopGames()
	If adoption.WIKill05.IsRunning()
		adoption.WIKill05.Stop()
	EndIf
	If adoption.BYOHRelationshipAdoptableOrphanage.IsRunning()
		(adoption.BYOHRelationshipAdoptableOrphanage as BYOHRelationshipAdoptableOrphanageSc).CheckAdoptOrphanageChild(child, 1)
	EndIf
	If adoption.BYOHRelationshipAdoptableUrchins.IsRunning()
		(adoption.BYOHRelationshipAdoptableUrchins as BYOHRelationshipAdoptableUrchinScript).CheckAdoptUrchinChild(child, 1)
	EndIf
	child.SetActorValue("Variable06", 0)
	child.SetActorValue("Variable07", 0)
	child.SetActorValue("Variable08", 0)
	child.SetRelationshipRank(Game.GetPlayer(), 0)
	If !adoption.Child1.GetReference()
		adoption.Child1.ForceRefTo(child)
		adoption.numChildrenAdopted = 1
	EndIf
	AddChild(child, home)
	adoption.lastChildAdoptedTimestamp = Utility.GetCurrentGameTime() + 3
	adoption.playerLastSeen = Utility.GetCurrentGameTime()
	child.BlockActivation(False)
	Game.AddAchievement(61)
EndFunction

Function SendVanillaEvent(Actor child) global
	BYOHRelationshipAdoptionScript adoption = GetAdoption()
	Quest newAdoption = adoption.BYOHRelationshipAdoptionNewAdoptionHandler
	newAdoption.Stop()
	adoption.BYOHAdoptionNewAdoptionEvent.SendStoryEvent(None, child)
	Utility.Wait(5)
	newAdoption.Stop()
EndFunction

Function RegisterHome(Location home) global
	If GetHomeNumber(home) == 119
		CCHouseQuestScript houses = Game.GetFormFromFile(0xDDB, "HearthFires.esm") as CCHouseQuestScript
		houses.SetHouseData(119, GetHomeMarker(home), home, GetHomeSurroundings(home))
		houses.SetHouseOwned(119)
		houses.SetHasChildBedroom(119)
	EndIf
EndFunction

Function SetChildCount(int count) global
	GetAdoption().numChildrenAdopted = count
EndFunction

Function FirstChildMoved(Location home) global
	BYOHRelationshipAdoptionScript adoption = GetAdoption()
	Quest scheduler = adoption.BYOHRelationshipAdoptionScheduler
	RegisterHome(home)
	adoption.newHome = GetHomeNumber(home)
	scheduler.Stop()
	int tries = 0
	While adoption.Child1.GetReference().GetCurrentLocation() != home && tries < 20
		Utility.Wait(0.5)
		tries += 1
	EndWhile
	tries = 0
	While scheduler.IsRunning() && tries < 20
		Utility.Wait(0.5)
		tries += 1
	EndWhile
	scheduler.SetStage(0)
	tries = 0
	While !scheduler.IsRunning() && tries < 10
		Utility.Wait(0.5)
		scheduler.SetStage(0)
		tries += 1
	EndWhile
	adoption.currentHome = adoption.newHome
	PlayerAtHome(home, GetHomeSurroundings(home))
EndFunction

Function ComeHome(Location home, Actor child, Actor sibling, bool familyHome, bool showChest) global
	BYOHRelationshipAdoptionScript adoption = GetAdoption()
	StopFamilyLifeScene()
	Form gold = Game.GetFormFromFile(0xF, "Skyrim.esm")
	If adoption.GiftStoredValueChild1 > 0 && adoption.Child1.GetActorRef()
		adoption.Child1.GetActorRef().AddItem(gold, adoption.GiftStoredValueChild1)
	EndIf
	If adoption.GiftStoredValueChild2 > 0 && adoption.Child2.GetActorRef()
		adoption.Child2.GetActorRef().AddItem(gold, adoption.GiftStoredValueChild2)
	EndIf
	adoption.GiftStoredValueChild1 = 0
	adoption.GiftStoredValueChild2 = 0
	If adoption.TransientCritter.GetActorRef()
		adoption.RejectCritter()
	EndIf
	adoption.ForcegreetEventReady = False
	If !familyHome
		If child != adoption.Child1.GetActorRef()
			FillSlot(adoption.Child2, child)
			RejoinFamily()
		EndIf
		int number = PickEvent(home, child, sibling)
		StartEvent(adoption, child, number)
		If number == 17
			(GetFamilyLifeForm(0x90E) as Scene).Start()
		EndIf
		Return
	EndIf
	BYOHRelationshipAdoptionSc scheduler = adoption.BYOHRelationshipAdoptionScheduler as BYOHRelationshipAdoptionSc
	int tries = 0
	While !(scheduler as Quest).IsRunning() && tries < 40
		Utility.Wait(0.5)
		tries += 1
	EndWhile
	FillSlot(adoption.Child2, child)
	FillSlot(scheduler.Child1, adoption.Child1.GetActorRef())
	FillSlot(scheduler.Child2, child)
	RejoinFamily()
	If !adoption.SchedulerSceneMarker1.GetReference()
		adoption.SchedulerSceneMarker1.ForceRefTo(GetHomeMarker(home))
	EndIf
	If !adoption.SchedulerSceneMarker2.GetReference()
		adoption.SchedulerSceneMarker2.ForceRefTo(GetHomeMarker(home))
	EndIf
	If showChest
		adoption.BlockGames(adoption.Child1.GetActorRef())
		StartEvent(adoption, adoption.Child1.GetActorRef(), 3)
	ElseIf IsTattlingOpen()
		If !child
			child = adoption.Child1.GetActorRef()
		EndIf
		StartEvent(adoption, child, Utility.RandomInt(10, 13))
	Else
		adoption.ReadyForcegreetEvent()
	EndIf
EndFunction

Form Function GetFamilyLifeForm(int id) global
	If !Game.IsPluginInstalled("IDE Hearthfire.esp")
		Return None
	EndIf
	Return Game.GetFormFromFile(id, "IDE Hearthfire.esp")
EndFunction

bool Function IsTattlingOpen() global
	GlobalVariable tattling = GetFamilyLifeForm(0xA56) as GlobalVariable
	Return tattling && tattling.GetValueInt() == 1
EndFunction

Function StopFamilyLifeScene() global
	Scene banter = GetFamilyLifeForm(0x90E) as Scene
	If banter && banter.IsPlaying()
		banter.Stop()
		Utility.Wait(1)
	EndIf
EndFunction

bool Function HasChildVoice(Actor child) global
	VoiceType voice = child.GetActorBase().GetVoiceType()
	Return voice == Game.GetFormFromFile(0x13AE8, "Skyrim.esm") || voice == Game.GetFormFromFile(0x13AE9, "Skyrim.esm")
EndFunction

bool Function AreBothIn(Actor child, Actor sibling, Faction group) global
	Return child.IsInFaction(group) && sibling.IsInFaction(group)
EndFunction

int Function PickEvent(Location home, Actor child, Actor sibling) global
	int number = Utility.RandomInt(10, 13)
	Quest familyLife = GetFamilyLifeForm(0x800) as Quest
	If !familyLife || !familyLife.IsRunning() || IsTattlingOpen() || !HasChildVoice(child)
		Return number
	EndIf
	If !home.HasKeyword(Game.GetFormFromFile(0xFC1A3, "Skyrim.esm") as Keyword) || Utility.RandomInt(1, 10) <= 2
		Return number
	EndIf
	bool pair = sibling && HasChildVoice(sibling)
	FillSlot(familyLife.GetAlias(26) as ReferenceAlias, child)
	If pair
		FillSlot(familyLife.GetAlias(27) as ReferenceAlias, sibling)
		number = Utility.RandomInt(14, 17)
	Else
		number = Utility.RandomInt(14, 15)
	EndIf
	If number == 15
		GlobalVariable questions = GetFamilyLifeForm(0xB3F) as GlobalVariable
		int left = questions.GetValueInt()
		If left > 1
			questions.SetValueInt(left - 1)
			number = Utility.RandomInt(10, 14)
		ElseIf left == 1
			questions.SetValueInt(3)
		EndIf
	ElseIf number == 16
		If AreBothIn(child, sibling, GetFamilyLifeForm(0x805) as Faction) || AreBothIn(child, sibling, GetFamilyLifeForm(0x806) as Faction)
			number = 17
		EndIf
	EndIf
	Return number
EndFunction

Function ReopenAdoptions() global
	BYOHRelationshipAdoptableScript adoptable = Game.GetFormFromFile(0x4291, "HearthFires.esm") as BYOHRelationshipAdoptableScript
	BYOHRelationshipAdoptableOrphanageSc orphanage = adoptable.BYOHRelationshipAdoptableOrphanage as BYOHRelationshipAdoptableOrphanageSc
	If (orphanage as Quest).IsRunning()
		If (orphanage.ConstanceMichelRef as Actor).IsDead()
			orphanage.OnUpdateGameTime()
		ElseIf (orphanage as Quest).GetStage() >= 100
			orphanage.EnableOrphanageAdoptions()
		EndIf
	EndIf
	BYOHRelationshipAdoptableUrchinScript urchins = adoptable.BYOHRelationshipAdoptableUrchins as BYOHRelationshipAdoptableUrchinScript
	Actor sofie = urchins.Sofie.GetActorRef()
	If sofie && sofie.GetActorValue("Variable07") == 1 && sofie.GetFactionRank(adoptable.BYOHRelationshipAdoptableFaction) < 0
		sofie.SetFactionRank(adoptable.BYOHRelationshipAdoptableFaction, 2)
	EndIf
	adoptable.OnUpdateGameTime()
EndFunction

Function StartEvent(BYOHRelationshipAdoptionScript adoption, Actor child, int number) global
	adoption.StopGames()
	adoption.ForcegreetEventReady = True
	child.SetActorValue("Variable07", number)
	child.EvaluatePackage()
EndFunction

Function FillSlot(ReferenceAlias slot, Actor child) global
	If !child
		slot.Clear()
	ElseIf slot.GetActorRef() != child
		slot.ForceRefTo(child)
	EndIf
EndFunction

Function PlayerAtHome(Location home, Location surroundings) global
	BYOHRelationshipAdoptionScript adoption = GetAdoption()
	adoption.CurrentHomeHouse.ForceLocationTo(home)
	If surroundings
		adoption.CurrentHomeExterior.ForceLocationTo(surroundings)
	EndIf
	ObjectReference chest = GetHomeChest(home)
	If chest
		(adoption.BYOHRelationshipAdoptionScheduler as BYOHRelationshipAdoptionSc).ChildChest.ForceRefTo(chest)
	EndIf
EndFunction
