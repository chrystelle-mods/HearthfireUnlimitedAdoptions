Scriptname BYOH_TIF__01003E06 Extends TopicInfo Hidden

Function Fragment_0(ObjectReference akSpeakerRef)
EndFunction

Function Fragment_1(ObjectReference akSpeakerRef)
	HearthfireUnlimitedAdoptions.Adopt(akSpeakerRef as Actor)
	If FlowerBasketDrop
		akSpeakerRef.RemoveItem(FlowerBasketDrop, 9999)
	EndIf
EndFunction

Quest Property RelationshipAdoption Auto
MiscObject Property FlowerBasketDrop Auto
