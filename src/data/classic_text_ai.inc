// The names of the AI scripts in the TrigEdit+ text (classic_text_plus.inc), with the number that each one has in the map (its
// four letters). The list is TrigEditPlus's (MIT License, Copyright (c) 2014 trgk).

struct TextAiScript {
    const char* name;
    uint32_t id;
};
static const TextAiScript kTextAiScripts[] = {
    {"Terran Custom Level", 0x75434D54},  // TMCu
    {"Zerg Custom Level", 0x75434D5A},  // ZMCu
    {"Protoss Custom Level", 0x75434D50},  // PMCu
    {"Terran Expansion Custom Level", 0x78434D54},  // TMCx
    {"Zerg Expansion Custom Level", 0x78434D5A},  // ZMCx
    {"Protoss Expansion Custom Level", 0x78434D50},  // PMCx
    {"Terran Campaign Easy", 0x664F4C54},  // TLOf
    {"Terran Campaign Medium", 0x44454D54},  // TMED
    {"Terran Campaign Difficult", 0x66494854},  // THIf
    {"Terran Campaign Insane", 0x50555354},  // TSUP
    {"Terran Campaign Area Town", 0x45524154},  // TARE
    {"Zerg Campaign Easy", 0x664F4C5A},  // ZLOf
    {"Zerg Campaign Medium", 0x44454D5A},  // ZMED
    {"Zerg Campaign Difficult", 0x6649485A},  // ZHIf
    {"Zerg Campaign Insane", 0x5055535A},  // ZSUP
    {"Zerg Campaign Area Town", 0x4552415A},  // ZARE
    {"Protoss Campaign Easy", 0x664F4C50},  // PLOf
    {"Protoss Campaign Medium", 0x44454D50},  // PMED
    {"Protoss Campaign Difficult", 0x66494850},  // PHIf
    {"Protoss Campaign Insane", 0x50555350},  // PSUP
    {"Protoss Campaign Area Town", 0x45524150},  // PARE
    {"Expansion Terran Campaign Easy", 0x784F4C54},  // TLOx
    {"Expansion Terran Campaign Medium", 0x78454D54},  // TMEx
    {"Expansion Terran Campaign Difficult", 0x78494854},  // THIx
    {"Expansion Terran Campaign Insane", 0x78555354},  // TSUx
    {"Expansion Terran Campaign Area Town", 0x78524154},  // TARx
    {"Expansion Zerg Campaign Easy", 0x784F4C5A},  // ZLOx
    {"Expansion Zerg Campaign Medium", 0x78454D5A},  // ZMEx
    {"Expansion Zerg Campaign Difficult", 0x7849485A},  // ZHIx
    {"Expansion Zerg Campaign Insane", 0x7855535A},  // ZSUx
    {"Expansion Zerg Campaign Area Town", 0x7852415A},  // ZARx
    {"Expansion Protoss Campaign Easy", 0x784F4C50},  // PLOx
    {"Expansion Protoss Campaign Medium", 0x78454D50},  // PMEx
    {"Expansion Protoss Campaign Difficult", 0x78494850},  // PHIx
    {"Expansion Protoss Campaign Insane", 0x78555350},  // PSUx
    {"Expansion Protoss Campaign Area Town", 0x78524150},  // PARx
    {"Send All Units on Strategic Suicide Missions", 0x63697553},  // Suic
    {"Send All Units on Random Suicide Missions", 0x52697553},  // SuiR
    {"Switch Computer Player to Rescue Passive", 0x75637352},  // Rscu
    {"Turn ON Shared Vision for Player 1", 0x3069562B},  // +Vi0
    {"Turn ON Shared Vision for Player 2", 0x3169562B},  // +Vi1
    {"Turn ON Shared Vision for Player 3", 0x3269562B},  // +Vi2
    {"Turn ON Shared Vision for Player 4", 0x3369562B},  // +Vi3
    {"Turn ON Shared Vision for Player 5", 0x3469562B},  // +Vi4
    {"Turn ON Shared Vision for Player 6", 0x3569562B},  // +Vi5
    {"Turn ON Shared Vision for Player 7", 0x3669562B},  // +Vi6
    {"Turn ON Shared Vision for Player 8", 0x3769562B},  // +Vi7
    {"Turn OFF Shared Vision for Player 1", 0x3069562D},  // -Vi0
    {"Turn OFF Shared Vision for Player 2", 0x3169562D},  // -Vi1
    {"Turn OFF Shared Vision for Player 3", 0x3269562D},  // -Vi2
    {"Turn OFF Shared Vision for Player 4", 0x3369562D},  // -Vi3
    {"Turn OFF Shared Vision for Player 5", 0x3469562D},  // -Vi4
    {"Turn OFF Shared Vision for Player 6", 0x3569562D},  // -Vi5
    {"Turn OFF Shared Vision for Player 7", 0x3669562D},  // -Vi6
    {"Turn OFF Shared Vision for Player 8", 0x3769562D},  // -Vi7
    {"Move Dark Templars to Region", 0x6554764D},  // MvTe
    {"Clear Previous Combat Data", 0x43726C43},  // ClrC
    {"Set Player to Enemy", 0x796D6E45},  // Enmy
    {"Set Player to Ally  ", 0x796C6C41},  // Ally
    {"Value This Area Higher", 0x41756C56},  // VluA
    {"Enter Closest Bunker", 0x6B426E45},  // EnBk
    {"Set Generic Command Target", 0x67547453},  // StTg
    {"Make These Units Patrol", 0x74507453},  // StPt
    {"Enter Transport", 0x72546E45},  // EnTr
    {"Exit Transport", 0x72547845},  // ExTr
    {"AI Nuke Here", 0x6548754E},  // NuHe
    {"AI Harass Here", 0x65486148},  // HaHe
    {"Set Unit Order To: Junk Yard Dog", 0x6744594A},  // JYDg
    {"Disruption Web Here", 0x65485744},  // DWHe
    {"Recall Here", 0x65486552},  // ReHe
    {"Terran 3 - Zerg Town", 0x33726554},  // Ter3
    {"Terran 5 - Terran Main Town", 0x35726554},  // Ter5
    {"Terran 5 - Terran Harvest Town", 0x48356554},  // Te5H
    {"Terran 6 - Air Attack Zerg", 0x36726554},  // Ter6
    {"Terran 6 - Ground Attack Zerg", 0x62366554},  // Te6b
    {"Terran 6 - Zerg Support Town", 0x63366554},  // Te6c
    {"Terran 7 - Bottom Zerg Town", 0x37726554},  // Ter7
    {"Terran 7 - Right Zerg Town", 0x73376554},  // Te7s
    {"Terran 7 - Middle Zerg Town", 0x6D376554},  // Te7m
    {"Terran 8 - Confederate Town", 0x38726554},  // Ter8
    {"Terran 9 - Light Attack", 0x4C397254},  // Tr9L
    {"Terran 9 - Heavy Attack", 0x48397254},  // Tr9H
    {"Terran 10 - Confederate Towns", 0x30316554},  // Te10
    {"Terran 11 - Zerg Town", 0x7A313154},  // T11z
    {"Terran 11 - Lower Protoss Town", 0x61313154},  // T11a
    {"Terran 11 - Upper Protoss Town", 0x62313154},  // T11b
    {"Terran 12 - Nuke Town", 0x4E323154},  // T12N
    {"Terran 12 - Phoenix Town", 0x50323154},  // T12P
    {"Terran 12 - Tank Town", 0x54323154},  // T12T
    {"Terran 1 - Electronic Distribution", 0x31444554},  // TED1
    {"Terran 2 - Electronic Distribution", 0x32444554},  // TED2
    {"Terran 3 - Electronic Distribution", 0x33444554},  // TED3
    {"Terran 1 - Shareware", 0x31575354},  // TSW1
    {"Terran 2 - Shareware", 0x32575354},  // TSW2
    {"Terran 3 - Shareware", 0x33575354},  // TSW3
    {"Terran 4 - Shareware", 0x34575354},  // TSW4
    {"Terran 5 - Shareware", 0x35575354},  // TSW5
    {"Zerg 1 - Terran Town", 0x3172655A},  // Zer1
    {"Zerg 2 - Protoss Town", 0x3272655A},  // Zer2
    {"Zerg 3 - Terran Town", 0x3372655A},  // Zer3
    {"Zerg 4 - Right Terran Town", 0x3472655A},  // Zer4
    {"Zerg 4 - Lower Terran Town", 0x5334655A},  // Ze4S
    {"Zerg 6 - Protoss Town", 0x3672655A},  // Zer6
    {"Zerg 7 - Air Town", 0x6137725A},  // Zr7a
    {"Zerg 7 - Ground Town", 0x6737725A},  // Zr7g
    {"Zerg 7 - Support Town", 0x7337725A},  // Zr7s
    {"Zerg 8 - Scout Town", 0x3872655A},  // Zer8
    {"Zerg 8 - Templar Town", 0x5438655A},  // Ze8T
    {"Zerg 9 - Teal Protoss", 0x3972655A},  // Zer9
    {"Zerg 9 - Left Yellow Protoss", 0x796C395A},  // Z9ly
    {"Zerg 9 - Right Yellow Protoss", 0x7972395A},  // Z9ry
    {"Zerg 9 - Left Orange Protoss", 0x6F6C395A},  // Z9lo
    {"Zerg 9 - Right Orange Protoss", 0x6F72395A},  // Z9ro
    {"Zerg 10 - Left Teal (Attack", 0x6130315A},  // Z10a
    {"Zerg 10 - Right Teal (Support", 0x6230315A},  // Z10b
    {"Zerg 10 - Left Yellow (Support", 0x6330315A},  // Z10c
    {"Zerg 10 - Right Yellow (Attack", 0x6430315A},  // Z10d
    {"Zerg 10 - Red Protoss", 0x6530315A},  // Z10e
    {"Protoss 1 - Zerg Town", 0x316F7250},  // Pro1
    {"Protoss 2 - Zerg Town", 0x326F7250},  // Pro2
    {"Protoss 3 - Air Zerg Town", 0x52337250},  // Pr3R
    {"Protoss 3 - Ground Zerg Town", 0x47337250},  // Pr3G
    {"Protoss 4 - Zerg Town", 0x346F7250},  // Pro4
    {"Protoss 5 - Zerg Town Island", 0x49357250},  // Pr5I
    {"Protoss 5 - Zerg Town Base", 0x42357250},  // Pr5B
    {"Protoss 7 - Left Protoss Town", 0x376F7250},  // Pro7
    {"Protoss 7 - Right Protoss Town", 0x42377250},  // Pr7B
    {"Protoss 7 - Shrine Protoss", 0x53377250},  // Pr7S
    {"Protoss 8 - Left Protoss Town", 0x386F7250},  // Pro8
    {"Protoss 8 - Right Protoss Town", 0x42387250},  // Pr8B
    {"Protoss 8 - Protoss Defenders", 0x44387250},  // Pr8D
    {"Protoss 9 - Ground Zerg", 0x396F7250},  // Pro9
    {"Protoss 9 - Air Zerg", 0x57397250},  // Pr9W
    {"Protoss 9 - Spell Zerg", 0x59397250},  // Pr9Y
    {"Protoss 10 - Mini-Towns", 0x30317250},  // Pr10
    {"Protoss 10 - Mini-Town Master", 0x43303150},  // P10C
    {"Protoss 10 - Overmind Defenders", 0x6F303150},  // P10o
    {"Brood Wars Protoss 1 - Town A", 0x41314250},  // PB1A
    {"Brood Wars Protoss 1 - Town B", 0x42314250},  // PB1B
    {"Brood Wars Protoss 1 - Town C", 0x43314250},  // PB1C
    {"Brood Wars Protoss 1 - Town D", 0x44314250},  // PB1D
    {"Brood Wars Protoss 1 - Town E", 0x45314250},  // PB1E
    {"Brood Wars Protoss 1 - Town F", 0x46314250},  // PB1F
    {"Brood Wars Protoss 2 - Town A", 0x41324250},  // PB2A
    {"Brood Wars Protoss 2 - Town B", 0x42324250},  // PB2B
    {"Brood Wars Protoss 2 - Town C", 0x43324250},  // PB2C
    {"Brood Wars Protoss 2 - Town D", 0x44324250},  // PB2D
    {"Brood Wars Protoss 2 - Town E", 0x45324250},  // PB2E
    {"Brood Wars Protoss 2 - Town F", 0x46324250},  // PB2F
    {"Brood Wars Protoss 3 - Town A", 0x41334250},  // PB3A
    {"Brood Wars Protoss 3 - Town B", 0x42334250},  // PB3B
    {"Brood Wars Protoss 3 - Town C", 0x43334250},  // PB3C
    {"Brood Wars Protoss 3 - Town D", 0x44334250},  // PB3D
    {"Brood Wars Protoss 3 - Town E", 0x45334250},  // PB3E
    {"Brood Wars Protoss 3 - Town F", 0x46334250},  // PB3F
    {"Brood Wars Protoss 4 - Town A", 0x41344250},  // PB4A
    {"Brood Wars Protoss 4 - Town B", 0x42344250},  // PB4B
    {"Brood Wars Protoss 4 - Town C", 0x43344250},  // PB4C
    {"Brood Wars Protoss 4 - Town D", 0x44344250},  // PB4D
    {"Brood Wars Protoss 4 - Town E", 0x45344250},  // PB4E
    {"Brood Wars Protoss 4 - Town F", 0x46344250},  // PB4F
    {"Brood Wars Protoss 5 - Town A", 0x41354250},  // PB5A
    {"Brood Wars Protoss 5 - Town B", 0x42354250},  // PB5B
    {"Brood Wars Protoss 5 - Town C", 0x43354250},  // PB5C
    {"Brood Wars Protoss 5 - Town D", 0x44354250},  // PB5D
    {"Brood Wars Protoss 5 - Town E", 0x45354250},  // PB5E
    {"Brood Wars Protoss 5 - Town F", 0x46354250},  // PB5F
    {"Brood Wars Protoss 6 - Town A", 0x41364250},  // PB6A
    {"Brood Wars Protoss 6 - Town B", 0x42364250},  // PB6B
    {"Brood Wars Protoss 6 - Town C", 0x43364250},  // PB6C
    {"Brood Wars Protoss 6 - Town D", 0x44364250},  // PB6D
    {"Brood Wars Protoss 6 - Town E", 0x45364250},  // PB6E
    {"Brood Wars Protoss 6 - Town F", 0x46364250},  // PB6F
    {"Brood Wars Protoss 7 - Town A", 0x41374250},  // PB7A
    {"Brood Wars Protoss 7 - Town B", 0x42374250},  // PB7B
    {"Brood Wars Protoss 7 - Town C", 0x43374250},  // PB7C
    {"Brood Wars Protoss 7 - Town D", 0x44374250},  // PB7D
    {"Brood Wars Protoss 7 - Town E", 0x45374250},  // PB7E
    {"Brood Wars Protoss 7 - Town F", 0x46374250},  // PB7F
    {"Brood Wars Protoss 8 - Town A", 0x41384250},  // PB8A
    {"Brood Wars Protoss 8 - Town B", 0x42384250},  // PB8B
    {"Brood Wars Protoss 8 - Town C", 0x43384250},  // PB8C
    {"Brood Wars Protoss 8 - Town D", 0x44384250},  // PB8D
    {"Brood Wars Protoss 8 - Town E", 0x45384250},  // PB8E
    {"Brood Wars Protoss 8 - Town F", 0x46384250},  // PB8F
    {"Brood Wars Terran 1 - Town A", 0x41314254},  // TB1A
    {"Brood Wars Terran 1 - Town B", 0x42314254},  // TB1B
    {"Brood Wars Terran 1 - Town C", 0x43314254},  // TB1C
    {"Brood Wars Terran 1 - Town D", 0x44314254},  // TB1D
    {"Brood Wars Terran 1 - Town E", 0x45314254},  // TB1E
    {"Brood Wars Terran 1 - Town F", 0x46314254},  // TB1F
    {"Brood Wars Terran 2 - Town A", 0x41324254},  // TB2A
    {"Brood Wars Terran 2 - Town B", 0x42324254},  // TB2B
    {"Brood Wars Terran 2 - Town C", 0x43324254},  // TB2C
    {"Brood Wars Terran 2 - Town D", 0x44324254},  // TB2D
    {"Brood Wars Terran 2 - Town E", 0x45324254},  // TB2E
    {"Brood Wars Terran 2 - Town F", 0x46324254},  // TB2F
    {"Brood Wars Terran 3 - Town A", 0x41334254},  // TB3A
    {"Brood Wars Terran 3 - Town B", 0x42334254},  // TB3B
    {"Brood Wars Terran 3 - Town C", 0x43334254},  // TB3C
    {"Brood Wars Terran 3 - Town D", 0x44334254},  // TB3D
    {"Brood Wars Terran 3 - Town E", 0x45334254},  // TB3E
    {"Brood Wars Terran 3 - Town F", 0x46334254},  // TB3F
    {"Brood Wars Terran 4 - Town A", 0x41344254},  // TB4A
    {"Brood Wars Terran 4 - Town B", 0x42344254},  // TB4B
    {"Brood Wars Terran 4 - Town C", 0x43344254},  // TB4C
    {"Brood Wars Terran 4 - Town D", 0x44344254},  // TB4D
    {"Brood Wars Terran 4 - Town E", 0x45344254},  // TB4E
    {"Brood Wars Terran 4 - Town F", 0x46344254},  // TB4F
    {"Brood Wars Terran 5 - Town A", 0x41354254},  // TB5A
    {"Brood Wars Terran 5 - Town B", 0x42354254},  // TB5B
    {"Brood Wars Terran 5 - Town C", 0x43354254},  // TB5C
    {"Brood Wars Terran 5 - Town D", 0x44354254},  // TB5D
    {"Brood Wars Terran 5 - Town E", 0x45354254},  // TB5E
    {"Brood Wars Terran 5 - Town F", 0x46354254},  // TB5F
    {"Brood Wars Terran 6 - Town A", 0x41364254},  // TB6A
    {"Brood Wars Terran 6 - Town B", 0x42364254},  // TB6B
    {"Brood Wars Terran 6 - Town C", 0x43364254},  // TB6C
    {"Brood Wars Terran 6 - Town D", 0x44364254},  // TB6D
    {"Brood Wars Terran 6 - Town E", 0x45364254},  // TB6E
    {"Brood Wars Terran 6 - Town F", 0x46364254},  // TB6F
    {"Brood Wars Terran 7 - Town A", 0x41374254},  // TB7A
    {"Brood Wars Terran 7 - Town B", 0x42374254},  // TB7B
    {"Brood Wars Terran 7 - Town C", 0x43374254},  // TB7C
    {"Brood Wars Terran 7 - Town D", 0x44374254},  // TB7D
    {"Brood Wars Terran 7 - Town E", 0x45374254},  // TB7E
    {"Brood Wars Terran 7 - Town F", 0x46374254},  // TB7F
    {"Brood Wars Terran 8 - Town A", 0x41384254},  // TB8A
    {"Brood Wars Terran 8 - Town B", 0x42384254},  // TB8B
    {"Brood Wars Terran 8 - Town C", 0x43384254},  // TB8C
    {"Brood Wars Terran 8 - Town D", 0x44384254},  // TB8D
    {"Brood Wars Terran 8 - Town E", 0x45384254},  // TB8E
    {"Brood Wars Terran 8 - Town F", 0x46384254},  // TB8F
    {"Brood Wars Zerg 1 - Town A", 0x4131425A},  // ZB1A
    {"Brood Wars Zerg 1 - Town B", 0x4231425A},  // ZB1B
    {"Brood Wars Zerg 1 - Town C", 0x4331425A},  // ZB1C
    {"Brood Wars Zerg 1 - Town D", 0x4431425A},  // ZB1D
    {"Brood Wars Zerg 1 - Town E", 0x4531425A},  // ZB1E
    {"Brood Wars Zerg 1 - Town F", 0x4631425A},  // ZB1F
    {"Brood Wars Zerg 2 - Town A", 0x4132425A},  // ZB2A
    {"Brood Wars Zerg 2 - Town B", 0x4232425A},  // ZB2B
    {"Brood Wars Zerg 2 - Town C", 0x4332425A},  // ZB2C
    {"Brood Wars Zerg 2 - Town D", 0x4432425A},  // ZB2D
    {"Brood Wars Zerg 2 - Town E", 0x4532425A},  // ZB2E
    {"Brood Wars Zerg 2 - Town F", 0x4632425A},  // ZB2F
    {"Brood Wars Zerg 3 - Town A", 0x4133425A},  // ZB3A
    {"Brood Wars Zerg 3 - Town B", 0x4233425A},  // ZB3B
    {"Brood Wars Zerg 3 - Town C", 0x4333425A},  // ZB3C
    {"Brood Wars Zerg 3 - Town D", 0x4433425A},  // ZB3D
    {"Brood Wars Zerg 3 - Town E", 0x4533425A},  // ZB3E
    {"Brood Wars Zerg 3 - Town F", 0x4633425A},  // ZB3F
    {"Brood Wars Zerg 4 - Town A", 0x4134425A},  // ZB4A
    {"Brood Wars Zerg 4 - Town B", 0x4234425A},  // ZB4B
    {"Brood Wars Zerg 4 - Town C", 0x4334425A},  // ZB4C
    {"Brood Wars Zerg 4 - Town D", 0x4434425A},  // ZB4D
    {"Brood Wars Zerg 4 - Town E", 0x4534425A},  // ZB4E
    {"Brood Wars Zerg 4 - Town F", 0x4634425A},  // ZB4F
    {"Brood Wars Zerg 5 - Town A", 0x4135425A},  // ZB5A
    {"Brood Wars Zerg 5 - Town B", 0x4235425A},  // ZB5B
    {"Brood Wars Zerg 5 - Town C", 0x4335425A},  // ZB5C
    {"Brood Wars Zerg 5 - Town D", 0x4435425A},  // ZB5D
    {"Brood Wars Zerg 5 - Town E", 0x4535425A},  // ZB5E
    {"Brood Wars Zerg 5 - Town F", 0x4635425A},  // ZB5F
    {"Brood Wars Zerg 6 - Town A", 0x4136425A},  // ZB6A
    {"Brood Wars Zerg 6 - Town B", 0x4236425A},  // ZB6B
    {"Brood Wars Zerg 6 - Town C", 0x4336425A},  // ZB6C
    {"Brood Wars Zerg 6 - Town D", 0x4436425A},  // ZB6D
    {"Brood Wars Zerg 6 - Town E", 0x4536425A},  // ZB6E
    {"Brood Wars Zerg 6 - Town F", 0x4636425A},  // ZB6F
    {"Brood Wars Zerg 7 - Town A", 0x4137425A},  // ZB7A
    {"Brood Wars Zerg 7 - Town B", 0x4237425A},  // ZB7B
    {"Brood Wars Zerg 7 - Town C", 0x4337425A},  // ZB7C
    {"Brood Wars Zerg 7 - Town D", 0x4437425A},  // ZB7D
    {"Brood Wars Zerg 7 - Town E", 0x4537425A},  // ZB7E
    {"Brood Wars Zerg 7 - Town F", 0x4637425A},  // ZB7F
    {"Brood Wars Zerg 8 - Town A", 0x4138425A},  // ZB8A
    {"Brood Wars Zerg 8 - Town B", 0x4238425A},  // ZB8B
    {"Brood Wars Zerg 8 - Town C", 0x4338425A},  // ZB8C
    {"Brood Wars Zerg 8 - Town D", 0x4438425A},  // ZB8D
    {"Brood Wars Zerg 8 - Town E", 0x4538425A},  // ZB8E
    {"Brood Wars Zerg 8 - Town F", 0x4638425A},  // ZB8F
    {"Brood Wars Zerg 9 - Town A", 0x4139425A},  // ZB9A
    {"Brood Wars Zerg 9 - Town B", 0x4239425A},  // ZB9B
    {"Brood Wars Zerg 9 - Town C", 0x4339425A},  // ZB9C
    {"Brood Wars Zerg 9 - Town D", 0x4439425A},  // ZB9D
    {"Brood Wars Zerg 9 - Town E", 0x4539425A},  // ZB9E
    {"Brood Wars Zerg 9 - Town F", 0x4639425A},  // ZB9F
    {"Brood Wars Zerg 10 - Town A", 0x4130425A},  // ZB0A
    {"Brood Wars Zerg 10 - Town B", 0x4230425A},  // ZB0B
    {"Brood Wars Zerg 10 - Town C", 0x4330425A},  // ZB0C
    {"Brood Wars Zerg 10 - Town D", 0x4430425A},  // ZB0D
    {"Brood Wars Zerg 10 - Town E", 0x4530425A},  // ZB0E
    {"Brood Wars Zerg 10 - Town F", 0x4630425A},  // ZB0F
};
