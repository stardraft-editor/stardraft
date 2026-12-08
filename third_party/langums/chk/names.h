#pragma once

// Made once from LangUMS's README ("Built-in constants", MIT) and registermap.txt (MIT) by a script; see chk.h and
// third_party/langums/README.md.

namespace CHK
{

    inline const std::string UnitsByName[233] = {
        "TerranMarine", "TerranGhost", "TerranVulture", "TerranGoliath", "TerranGoliathTurret",
        "TerranSiegeTankTankMode", "TerranSiegeTankTankModeTurret", "TerranSCV", "TerranWraith", "TerranScienceVessel",
        "HeroGuiMontag", "TerranDropship", "TerranBattlecruiser", "TerranVultureSpiderMine", "TerranNuclearMissile",
        "TerranCivilian", "HeroSarahKerrigan", "HeroAlanSchezar", "HeroAlanSchezarTurret", "HeroJimRaynorVulture",
        "HeroJimRaynorMarine", "HeroTomKazansky", "HeroMagellan", "HeroEdmundDukeTankMode", "HeroEdmundDukeTankModeTurret",
        "HeroEdmundDukeSiegeMode", "HeroEdmundDukeSiegeModeTurret", "HeroArcturusMengsk", "HeroHyperion", "HeroNoradII",
        "TerranSiegeTankSiegeMode", "TerranSiegeTankSiegeModeTurret", "TerranFirebat", "SpellScannerSweep", "TerranMedic",
        "ZergLarva", "ZergEgg", "ZergZergling", "ZergHydralisk", "ZergUltralisk",
        "ZergBroodling", "ZergDrone", "ZergOverlord", "ZergMutalisk", "ZergGuardian",
        "ZergQueen", "ZergDefiler", "ZergScourge", "HeroTorrasque", "HeroMatriarch",
        "ZergInfestedTerran", "HeroInfestedKerrigan", "HeroUncleanOne", "HeroHunterKiller", "HeroDevouringOne",
        "HeroKukulzaMutalisk", "HeroKukulzaGuardian", "HeroYggdrasill", "TerranValkyrie", "ZergCocoon",
        "ProtossCorsair", "ProtossDarkTemplar", "ZergDevourer", "ProtossDarkArchon", "ProtossProbe",
        "ProtossZealot", "ProtossDragoon", "ProtossHighTemplar", "ProtossArchon", "ProtossShuttle",
        "ProtossScout", "ProtossArbiter", "ProtossCarrier", "ProtossInterceptor", "HeroDarkTemplar",
        "HeroZeratul", "HeroTassadarZeratulArchon", "HeroFenixZealot", "HeroFenixDragoon", "HeroTassadar",
        "HeroMojo", "HeroWarbringer", "HeroGantrithor", "ProtossReaver", "ProtossObserver",
        "ProtossScarab", "HeroDanimoth", "HeroAldaris", "HeroArtanis", "CritterRhynadon",
        "CritterBengalaas", "SpecialCargoShip", "SpecialMercenaryGunship", "CritterScantid", "CritterKakaru",
        "CritterRagnasaur", "CritterUrsadon", "ZergLurkerEgg", "HeroRaszagal", "HeroSamirDuran",
        "HeroAlexeiStukov", "SpecialMapRevealer", "HeroGerardDuGalle", "ZergLurker", "HeroInfestedDuran",
        "SpellDisruptionWeb", "TerranCommandCenter", "TerranComsatStation", "TerranNuclearSilo", "TerranSupplyDepot",
        "TerranRefinery", "TerranBarracks", "TerranAcademy", "TerranFactory", "TerranStarport",
        "TerranControlTower", "TerranScienceFacility", "TerranCovertOps", "TerranPhysicsLab", "UnusedTerran1",
        "TerranMachineShop", "UnusedTerran2", "TerranEngineeringBay", "TerranArmory", "TerranMissileTurret",
        "TerranBunker", "SpecialCrashedNoradII", "SpecialIonCannon", "PowerupUrajCrystal", "PowerupKhalisCrystal",
        "ZergInfestedCommandCenter", "ZergHatchery", "ZergLair", "ZergHive", "ZergNydusCanal",
        "ZergHydraliskDen", "ZergDefilerMound", "ZergGreaterSpire", "ZergQueensNest", "ZergEvolutionChamber",
        "ZergUltraliskCavern", "ZergSpire", "ZergSpawningPool", "ZergCreepColony", "ZergSporeColony",
        "UnusedZerg1", "ZergSunkenColony", "SpecialOvermindWithShell", "SpecialOvermind", "ZergExtractor",
        "SpecialMatureChrysalis", "SpecialCerebrate", "SpecialCerebrateDaggoth", "UnusedZerg2", "ProtossNexus",
        "ProtossRoboticsFacility", "ProtossPylon", "ProtossAssimilator", "UnusedProtoss1", "ProtossObservatory",
        "ProtossGateway", "UnusedProtoss2", "ProtossPhotonCannon", "ProtossCitadelofAdun", "ProtossCyberneticsCore",
        "ProtossTemplarArchives", "ProtossForge", "ProtossStargate", "SpecialStasisCellPrison", "ProtossFleetBeacon",
        "ProtossArbiterTribunal", "ProtossRoboticsSupportBay", "ProtossShieldBattery", "SpecialKhaydarinCrystalForm", "SpecialProtossTemple",
        "SpecialXelNagaTemple", "ResourceMineralField", "ResourceMineralFieldType2", "ResourceMineralFieldType3", "UnusedCave",
        "UnusedCaveIn", "UnusedCantina", "UnusedMiningPlatform", "UnusedIndependantCommandCenter", "SpecialIndependantStarport",
        "UnusedIndependantJumpGate", "UnusedRuins", "UnusedKhaydarinCrystalFormation", "ResourceVespeneGeyser", "SpecialWarpGate",
        "SpecialPsiDisrupter", "UnusedZergMarker", "UnusedTerranMarker", "UnusedProtossMarker", "SpecialZergBeacon",
        "SpecialTerranBeacon", "SpecialProtossBeacon", "SpecialZergFlagBeacon", "SpecialTerranFlagBeacon", "SpecialProtossFlagBeacon",
        "SpecialPowerGenerator", "SpecialOvermindCocoon", "SpellDarkSwarm", "SpecialFloorMissileTrap", "SpecialFloorHatch",
        "SpecialUpperLevelDoor", "SpecialRightUpperLevelDoor", "SpecialPitDoor", "SpecialRightPitDoor", "SpecialFloorGunTrap",
        "SpecialWallMissileTrap", "SpecialWallFlameTrap", "SpecialRightWallMissileTrap", "SpecialRightWallFlameTrap", "SpecialStartLocation",
        "PowerupFlag", "PowerupYoungChrysalis", "PowerupPsiEmitter", "PowerupDataDisk", "PowerupKhaydarinCrystal",
        "PowerupMineralClusterType1", "PowerupMineralClusterType2", "PowerupProtossGasOrbType1", "PowerupProtossGasOrbType2", "PowerupZergGasSacType1",
        "PowerupZergGasSacType2", "PowerupTerranGasTankType1", "PowerupTerranGasTankType2", "None", "AllUnits",
        "Men", "Buildings", "Factories",
    };

    inline const std::string PlayersByName[27] = {
        "Player1", "Player2", "Player3", "Player4", "Player5", "Player6", "Player7",
        "Player8", "Player9", "Player10", "Player11", "Player12", "", "",
        "", "", "NeutralPlayers", "AllPlayers", "Force1", "Force2", "Force3",
        "Force4", "", "", "", "", "",
    };

    // The unit types of registermap.txt, without Nuclear Missile, Disruption Web and Dark Swarm (they die in a normal
    // game).
    inline const UnitType UnusedUnitTypes[48] = {
        UnitType(4), UnitType(6), UnitType(18), UnitType(24), UnitType(26), UnitType(31), UnitType(91), UnitType(92), UnitType(101), UnitType(119),
        UnitType(121), UnitType(128), UnitType(129), UnitType(145), UnitType(153), UnitType(158), UnitType(161), UnitType(176), UnitType(177), UnitType(178),
        UnitType(179), UnitType(180), UnitType(181), UnitType(182), UnitType(183), UnitType(185), UnitType(186), UnitType(187), UnitType(188), UnitType(191),
        UnitType(192), UnitType(193), UnitType(194), UnitType(195), UnitType(196), UnitType(197), UnitType(198), UnitType(199), UnitType(204), UnitType(205),
        UnitType(206), UnitType(207), UnitType(208), UnitType(214), UnitType(215), UnitType(217), UnitType(218), UnitType(219),
    };

    // The AI scripts of the language whose four letters StarDraft has (the campaign town scripts are not here yet).
    inline const std::string AIScriptTypeNames[70] = {
        "JunkYardDog", "MoveDarkTemplarsToRegion", "ValueThisAreaHigher",
        "EnterClosestBunker", "SetGenericCommandTarget", "MakeTheseUnitsPatrol",
        "EnterTransport", "ExitTransport", "AINukeHere",
        "AIHarassHere", "CastDisruptionWeb", "CastRecall",
        "SendAllUnitsOnStrategicSuicideMissions", "SendAllUnitsOnRandomSuicideMissions", "TerranCustomLevel",
        "ZergCustomLevel", "ProtossCustomLevel", "TerranExpansionCustomLevel",
        "ZergExpansionCustomLevel", "ProtossExpansionCustomLevel", "TerranCampaignEasy",
        "TerranCampaignMedium", "TerranCampaignDifficult", "TerranCampaignInsane",
        "TerranCampaignAreaTown", "ZergCampaignEasy", "ZergCampaignMedium",
        "ZergCampaignDifficult", "ZergCampaignInsane", "ZergCampaignAreaTown",
        "ProtossCampaignEasy", "ProtossCampaignMedium", "ProtossCampaignDifficult",
        "ProtossCampaignInsane", "ProtossCampaignAreaTown", "ExpansionTerranCampaignEasy",
        "ExpansionTerranCampaignMedium", "ExpansionTerranCampaignDifficult", "ExpansionTerranCampaignInsane",
        "ExpansionTerranCampaignAreaTown", "ExpansionZergCampaignEasy", "ExpansionZergCampaignMedium",
        "ExpansionZergCampaignDifficult", "ExpansionZergCampaignInsane", "ExpansionZergCampaignAreaTown",
        "ExpansionProtossCampaignEasy", "ExpansionProtossCampaignMedium", "ExpansionProtossCampaignDifficult",
        "ExpansionProtossCampaignInsane", "ExpansionProtossCampaignAreaTown", "ClearPreviousCombatData",
        "SetPlayerToEnemyHere", "SetPlayerToAllyHere", "SwitchComputerPlayerToRescuePassive",
        "TurnOnSharedVisionOfPlayer1WithCurrentPlayer", "TurnOnSharedVisionOfPlayer2WithCurrentPlayer", "TurnOnSharedVisionOfPlayer3WithCurrentPlayer",
        "TurnOnSharedVisionOfPlayer4WithCurrentPlayer", "TurnOnSharedVisionOfPlayer5WithCurrentPlayer", "TurnOnSharedVisionOfPlayer6WithCurrentPlayer",
        "TurnOnSharedVisionOfPlayer7WithCurrentPlayer", "TurnOnSharedVisionOfPlayer8WithCurrentPlayer", "TurnOffSharedVisionOfPlayer1WithCurrentPlayer",
        "TurnOffSharedVisionOfPlayer2WithCurrentPlayer", "TurnOffSharedVisionOfPlayer3WithCurrentPlayer", "TurnOffSharedVisionOfPlayer4WithCurrentPlayer",
        "TurnOffSharedVisionOfPlayer5WithCurrentPlayer", "TurnOffSharedVisionOfPlayer6WithCurrentPlayer", "TurnOffSharedVisionOfPlayer7WithCurrentPlayer",
        "TurnOffSharedVisionOfPlayer8WithCurrentPlayer",
    };
    inline const std::string AIScriptNames[70] = {
        "JYDg", "MvTe", "VluA", "EnBk", "StTg", "StPt", "EnTr", "ExTr", "NuHe", "HaHe",
        "DWHe", "ReHe", "Suic", "SuiR", "TMCu", "ZMCu", "PMCu", "TMCx", "ZMCx", "PMCx",
        "TLOf", "TMEf", "THIf", "TSUP", "TARE", "ZLOf", "ZMEf", "ZHIf", "ZSUP", "ZARE",
        "PLOf", "PMEf", "PHIf", "PSUP", "PARE", "TLOx", "TMEx", "THIx", "TSUx", "TARx",
        "ZLOx", "ZMEx", "ZHIx", "ZSUx", "ZARx", "PLOx", "PMEx", "PHIx", "PSUx", "PARx",
        "ClrC", "Enmy", "Ally", "Rscu", "+Vi0", "+Vi1", "+Vi2", "+Vi3", "+Vi4", "+Vi5",
        "+Vi6", "+Vi7", "-Vi0", "-Vi1", "-Vi2", "-Vi3", "-Vi4", "-Vi5", "-Vi6", "-Vi7",
    };

}
