Scriptname BYOHRelationshipAdoptionPlayerScript extends ReferenceAlias

Quest property BYOHRelationshipAdoption Auto

Event OnLocationChange(Location oldLoc, Location newLoc)
	BYOHRelationshipAdoptionScript adoption = BYOHRelationshipAdoption as BYOHRelationshipAdoptionScript
	adoption.playerLastSeen = Utility.GetCurrentGameTime()
	adoption.PlayerLocationChanged(newLoc, oldLoc)
EndEvent
