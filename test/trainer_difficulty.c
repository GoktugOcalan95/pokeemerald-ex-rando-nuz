#include "global.h"
#include "battle.h"
#include "battle_setup.h"
#include "data.h"
#include "event_data.h"
#include "pokemon.h"
#include "save.h"
#include "species_randomizer.h"
#include "trainer_difficulty.h"
#include "trainer_randomizer.h"
#include "test/test.h"
#include "constants/flags.h"
#include "constants/form_change_types.h"
#include "constants/vars.h"

TEST("Trainer difficulty applies the level IV and party size matrix to campaign templates")
{
    u32 difficulty = 0;
    bool32 randomized = FALSE;
    for (u32 d = 0; d <= 2; d++)
        for (u32 r = 0; r < 2; r++)
            PARAMETRIZE { difficulty = d; randomized = r; }
    const u16 trainers[] = {TRAINER_CALVIN_1, TRAINER_ROXANNE_1, TRAINER_TATE_AND_LIZA_1,
        TRAINER_WALLY_MAUVILLE, TRAINER_WALLY_VR_1, TRAINER_BRENDAN_ROUTE_103_TREECKO};
    VarSet(VAR_RUN_RULE_DIFFICULTY, difficulty);
    if (randomized)
        FlagSet(FLAG_RUN_RULE_TRAINERS);
    else
        FlagClear(FLAG_RUN_RULE_TRAINERS);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER;
    for (u32 t = 0; t < ARRAY_COUNT(trainers); t++)
    {
        u32 id = trainers[t];
        const struct Trainer *trainer = GetRunTrainer(id);
        bool32 boss = t == 1 || t == 2 || t == 4;
        EXPECT_EQ(IsRunTrainerBoss(id), boss);
        u32 count = randomized && difficulty ? (boss ? 6 : min(6, trainer->partySize + difficulty)) : trainer->partySize;
        EXPECT_EQ(GetRunTrainerPartySize(id, trainer->partySize), count);
        EXPECT_EQ(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], id), randomized || difficulty);
        if (!randomized && !difficulty)
            continue;
        u32 lowest = 0;
        u32 aceLevel = trainer->party[0].lvl;
        for (u32 i = 1; i < trainer->partySize; i++)
        {
            if (trainer->party[i].lvl < trainer->party[lowest].lvl)
                lowest = i;
            aceLevel = max(aceLevel, trainer->party[i].lvl);
        }
        for (u32 i = 0; i < count; i++)
        {
            struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][i];
            const struct TrainerMon *entry = &trainer->party[i < trainer->partySize ? i : lowest];
            u32 expectedLevel = entry->lvl + (difficulty == 2 ? 1 : difficulty == 1 && !boss);
            if (difficulty == RUN_TRAINER_HARD && boss && entry->lvl < aceLevel)
                expectedLevel = min(entry->lvl + 1, aceLevel - 1);
            if (difficulty == RUN_TRAINER_HARD && i >= trainer->partySize)
                expectedLevel = entry->lvl;
            if (difficulty && id == TRAINER_TATE_AND_LIZA_1)
                expectedLevel -= 1;
            else if (difficulty && id == TRAINER_WALLY_VR_1)
                expectedLevel += 3;
            if (i < trainer->partySize)
                expectedLevel = max(expectedLevel, entry->lvl);
            EXPECT_EQ(GetMonData(mon, MON_DATA_LEVEL), expectedLevel);
            EXPECT_EQ(GetMonData(mon, MON_DATA_IVS), difficulty ? TRAINER_PARTY_IVS(31, 31, 31, 31, 31, 31) : entry->iv);
            if (!randomized)
                EXPECT_EQ(GetMonData(mon, MON_DATA_SPECIES), entry->species);
        }
        if (count < PARTY_SIZE)
            EXPECT_EQ(GetMonData(&gParties[B_TRAINER_OPPONENT_A][count], MON_DATA_SPECIES), SPECIES_NONE);
    }
}

TEST("Trainer difficulty Hard raises boss teammates while preserving the ace gap")
{
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_HARD);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_ROXANNE_1, 12), 13);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_ROXANNE_1, 14), 14);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_ROXANNE_1, 15), 15);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_TATE_AND_LIZA_1, 41), 41);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_TATE_AND_LIZA_1, 42), 42);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_CALVIN_1, 5), 6);
    EXPECT_EQ(GetRunTrainerLevel(TRAINER_CALVIN_1, 100), 100);
}

TEST("Trainer difficulty special rolls are independent, capped and protect the rival starter")
{
    FlagSet(FLAG_RUN_RULE_TRAINERS);
    const u16 trainers[] = {TRAINER_CALVIN_1, TRAINER_ROXANNE_1};
    for (u32 d = 0; d < 3; d++)
    {
        VarSet(VAR_RUN_RULE_DIFFICULTY, d);
        for (u32 t = 0; t < ARRAY_COUNT(trainers); t++)
        {
            u32 legends = 0, megas = 0, both = 0;
            for (u32 seed = 0; seed < 256; seed++)
            {
                gSaveBlock2Ptr->playerTrainerId[0] = seed;
                u32 legendary, mega;
                GetRunTrainerSpecialSlots(trainers[t], 6, 0, &legendary, &mega);
                EXPECT_NE(legendary, 0);
                EXPECT_NE(mega, 0);
                if (legendary < PARTY_SIZE && mega < PARTY_SIZE)
                {
                    EXPECT_NE(legendary, mega);
                    both++;
                }
                legends += legendary < PARTY_SIZE;
                megas += mega < PARTY_SIZE;
            }
            if (d == 0 || (d == 1 && t == 0))
            {
                EXPECT_EQ(legends, 0);
                EXPECT_EQ(megas, 0);
            }
            else
            {
                EXPECT_GT(legends, 0);
                EXPECT_GT(megas, 0);
                EXPECT_GT(both, 0);
            }
        }
    }
}

TEST("Trainer difficulty splits one battle's bonuses between two trainers spotting the player")
{
    const u16 pairs[][2] = {{TRAINER_CALVIN_1, TRAINER_ANDREW}, {TRAINER_RICK, TRAINER_TIANA}};
    FlagSet(FLAG_RUN_RULE_TRAINERS);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER | BATTLE_TYPE_DOUBLE | BATTLE_TYPE_TWO_OPPONENTS;
    for (u32 p = 0; p < ARRAY_COUNT(pairs); p++)
    {
        u16 a = pairs[p][0], b = pairs[p][1];
        u32 sizeA = GetRunTrainer(a)->partySize, sizeB = GetRunTrainer(b)->partySize;
        TRAINER_BATTLE_PARAM.opponentA = a;
        TRAINER_BATTLE_PARAM.opponentB = b;
        VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
        EXPECT_EQ(GetRunTrainerPartySize(a, sizeA), sizeA + 1);
        EXPECT_EQ(GetRunTrainerPartySize(b, sizeB), sizeB + 1);
        VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_HARD);
        u32 hardA = GetRunTrainerPartySize(a, sizeA), hardB = GetRunTrainerPartySize(b, sizeB);
        EXPECT_EQ(hardA + hardB, sizeA + sizeB + 1);
        if (sizeA < sizeB)
            EXPECT_EQ(hardA, sizeA + 1);
    }

    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
    TRAINER_BATTLE_PARAM.opponentA = TRAINER_RICK;
    TRAINER_BATTLE_PARAM.opponentB = TRAINER_TIANA;
    u32 split = 0;
    for (u32 seed = 0; seed < 1024; seed++)
    {
        gSaveBlock2Ptr->playerTrainerId[0] = seed;
        gSaveBlock2Ptr->playerTrainerId[1] = seed >> 8;
        u32 legendaryA, megaA, legendaryB, megaB;
        GetRunTrainerSpecialSlots(TRAINER_RICK, 3, PARTY_SIZE, &legendaryA, &megaA);
        GetRunTrainerSpecialSlots(TRAINER_TIANA, 3, PARTY_SIZE, &legendaryB, &megaB);
        EXPECT((legendaryA == PARTY_SIZE) || (legendaryB == PARTY_SIZE));
        EXPECT((megaA == PARTY_SIZE) || (megaB == PARTY_SIZE));
        if ((legendaryA < PARTY_SIZE || legendaryB < PARTY_SIZE) && (megaA < PARTY_SIZE || megaB < PARTY_SIZE))
        {
            EXPECT_EQ(legendaryA < PARTY_SIZE, megaB < PARTY_SIZE);
            split++;
        }
    }
    EXPECT_GT(split, 0);
}

TEST("Trainer difficulty generates compatible Mega equipment despite item bans and zeros EVs")
{
    FlagSet(FLAG_RUN_RULE_TRAINERS);
    FlagSet(FLAG_RUN_RULE_ITEMS);
    FlagSet(FLAG_RUN_RULE_BAN_MEGA_STONES);
    FlagSet(FLAG_RUN_RULE_BAN_Z_CRYSTALS);
    FlagSet(FLAG_RUN_RULE_BAN_TERA_SHARDS);
    FlagSet(FLAG_RUN_RULE_BAN_TYPE_GEMS);
    FlagSet(FLAG_RUN_RULE_NO_EV_GAIN);
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER;
    u32 legendary, mega;
    for (u32 seed = 0; seed < 256; seed++)
    {
        gSaveBlock2Ptr->playerTrainerId[0] = seed;
        GetRunTrainerSpecialSlots(TRAINER_ROXANNE_1, 6, PARTY_SIZE, &legendary, &mega);
        if (mega < PARTY_SIZE)
            break;
    }
    EXPECT_LT(mega, PARTY_SIZE);
    TRAINER_BATTLE_PARAM.opponentA = TRAINER_ROXANNE_1;
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], TRAINER_ROXANNE_1));
    struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][mega];
    u16 species = GetMonData(mon, MON_DATA_SPECIES);
    u16 item = GetMonData(mon, MON_DATA_HELD_ITEM);
    EXPECT(!IsRandomizerSpeciesLegendary(species));
    bool32 compatible = FALSE;
    const struct FormChange *changes = GetSpeciesFormChanges(species);
    for (u32 i = 0; changes != NULL && changes[i].method != FORM_CHANGE_TERMINATOR; i++)
        compatible |= changes[i].method == FORM_CHANGE_BATTLE_MEGA_EVOLUTION_ITEM && changes[i].param1 == item;
    EXPECT(compatible);
    for (u32 slot = 0; slot < PARTY_SIZE; slot++)
        EXPECT_EQ(CanRunTrainerSlotMegaEvolve(B_TRAINER_OPPONENT_A, slot), slot == mega);
    for (u32 i = 0; i < PARTY_SIZE; i++)
        for (u32 stat = 0; stat < NUM_STATS; stat++)
            EXPECT_EQ(GetMonData(&gParties[B_TRAINER_OPPONENT_A][i], MON_DATA_HP_EV + stat), 0);
}

TEST("Trainer difficulty reproduces expanded teams and equipment across save load")
{
    u16 values[PARTY_SIZE][7];
    FlagSet(FLAG_RUN_RULE_TRAINERS);
    FlagSet(FLAG_RUN_RULE_ITEMS);
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER | BATTLE_TYPE_DOUBLE | BATTLE_TYPE_TWO_OPPONENTS;
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], TRAINER_TATE_AND_LIZA_1));
    for (u32 i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][i];
        values[i][0] = GetMonData(mon, MON_DATA_SPECIES);
        values[i][1] = GetMonData(mon, MON_DATA_HELD_ITEM);
        values[i][2] = GetMonData(mon, MON_DATA_LEVEL);
        for (u32 j = 0; j < 4; j++)
            values[i][3 + j] = GetMonData(mon, MON_DATA_MOVE1 + j);
    }
    ClearSaveData();
    Save_ResetSaveCounters();
    EXPECT_EQ(TrySavingData(SAVE_NORMAL), SAVE_STATUS_OK);
    gSaveBlock2Ptr->playerTrainerId[0] ^= 1;
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_NORMAL);
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], TRAINER_TATE_AND_LIZA_1));
    EXPECT_EQ(LoadGameSave(SAVE_NORMAL), SAVE_STATUS_OK);
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], TRAINER_TATE_AND_LIZA_1));
    for (u32 i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][i];
        EXPECT_EQ(GetMonData(mon, MON_DATA_SPECIES), values[i][0]);
        EXPECT_EQ(GetMonData(mon, MON_DATA_HELD_ITEM), values[i][1]);
        EXPECT_EQ(GetMonData(mon, MON_DATA_LEVEL), values[i][2]);
        for (u32 j = 0; j < 4; j++)
            EXPECT_EQ(GetMonData(mon, MON_DATA_MOVE1 + j), values[i][3 + j]);
    }
}

TEST("Trainer difficulty blocks incidental item and move Mega evolution outside its special slot")
{
    FlagSet(FLAG_RUN_RULE_TRAINERS);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER;
    TRAINER_BATTLE_PARAM.opponentA = TRAINER_ROXANNE_1;
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], TRAINER_ROXANNE_1));
    for (u32 i = 0; i < PARTY_SIZE; i++)
        EXPECT(!CanRunTrainerSlotMegaEvolve(B_TRAINER_OPPONENT_A, i));
    EXPECT(CanRunTrainerSlotMegaEvolve(B_TRAINER_PLAYER, 0));
    EXPECT(CanRunTrainerSlotMegaEvolve(B_TRAINER_PARTNER, 0));
    FlagClear(FLAG_RUN_RULE_TRAINERS);
    EXPECT(CanRunTrainerSlotMegaEvolve(B_TRAINER_OPPONENT_A, 0));
}

TEST("Trainer difficulty Unfair follows the highest completed progression milestone")
{
    const u16 milestones[] = {FLAG_BADGE02_GET, FLAG_BADGE06_GET, FLAG_BADGE08_GET, FLAG_IS_CHAMPION};
    const u16 trainers[] = {TRAINER_CALVIN_1, TRAINER_BRAWLY_1, TRAINER_WINONA_1, TRAINER_JUAN_1, TRAINER_WALLACE};
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
    u32 tier = 0;
    // The eight-badge tier is deliberately below the Winona tier.
    static const u8 bonuses[] = {1, 2, 3, 2, 5};
    for (u32 i = 0; i <= ARRAY_COUNT(milestones); i++)
        PARAMETRIZE { tier = i; }
    {
        for (u32 i = 0; i < ARRAY_COUNT(milestones); i++)
            FlagClear(milestones[i]);
        if (tier)
            FlagSet(milestones[tier - 1]);
        for (u32 i = 0; i < ARRAY_COUNT(trainers); i++)
        {
            EXPECT_EQ(GetRunTrainerLevel(trainers[i], 10), 10 + bonuses[tier]);
            EXPECT_EQ(GetRunTrainerLevel(trainers[i], 99), 100);
        }
    }
}

TEST("Trainer difficulty Hard and Unfair retune rival, Wally and Tate & Liza levels")
{
    const u16 badges[] = {FLAG_BADGE01_GET, FLAG_BADGE02_GET, FLAG_BADGE06_GET, FLAG_BADGE08_GET};
    u16 trainer = 0, badge = 0;
    u32 hard = 0, unfair = 0;
    PARAMETRIZE { trainer = TRAINER_MAY_RUSTBORO_MUDKIP; badge = FLAG_BADGE01_GET; hard = 17; unfair = 18; }
    PARAMETRIZE { trainer = TRAINER_BRENDAN_ROUTE_110_TREECKO; badge = FLAG_BADGE02_GET; hard = 22; unfair = 24; }
    PARAMETRIZE { trainer = TRAINER_MAY_LILYCOVE_TORCHIC; badge = FLAG_BADGE06_GET; hard = 40; unfair = 43; }
    PARAMETRIZE { trainer = TRAINER_TATE_AND_LIZA_1; badge = FLAG_BADGE06_GET; hard = 42; unfair = 44; }
    PARAMETRIZE { trainer = TRAINER_WALLY_VR_1; badge = FLAG_BADGE08_GET; hard = 48; unfair = 50; }
    for (u32 i = 0; i < ARRAY_COUNT(badges); i++)
        FlagClear(badges[i]);
    FlagClear(FLAG_IS_CHAMPION);
    FlagClear(FLAG_RUN_RULE_TRAINERS);
    FlagSet(badge);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER;
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_HARD);
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], trainer));
    u32 hardAce = 0;
    for (u32 i = 0; i < PARTY_SIZE; i++)
        hardAce = max(hardAce, GetMonData(&gParties[B_TRAINER_OPPONENT_A][i], MON_DATA_LEVEL));
    VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_UNFAIR);
    EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], trainer));
    u32 unfairAce = 0;
    for (u32 i = 0; i < PARTY_SIZE; i++)
        unfairAce = max(unfairAce, GetMonData(&gParties[B_TRAINER_OPPONENT_A][i], MON_DATA_LEVEL));
    EXPECT_EQ(hardAce, hard);
    EXPECT_EQ(unfairAce, unfair);
    FlagClear(badge);
}

TEST("Trainer difficulty Hard and Unfair evolve the Lilycove rival starter to its final stage")
{
    const u16 trainers[] = {TRAINER_MAY_LILYCOVE_TREECKO, TRAINER_BRENDAN_LILYCOVE_TORCHIC, TRAINER_MAY_LILYCOVE_MUDKIP};
    const u16 finals[] = {SPECIES_BLAZIKEN, SPECIES_SWAMPERT, SPECIES_SCEPTILE};
    u32 difficulty = 0;
    bool32 randomized = FALSE;
    for (u32 d = RUN_TRAINER_HARD; d <= RUN_TRAINER_UNFAIR; d++)
        for (u32 r = 0; r < 2; r++)
            PARAMETRIZE { difficulty = d; randomized = r; }
    if (randomized)
        FlagSet(FLAG_RUN_RULE_TRAINERS);
    else
        FlagClear(FLAG_RUN_RULE_TRAINERS);
    gBattleTypeFlags = BATTLE_TYPE_TRAINER;
    for (u32 t = 0; t < ARRAY_COUNT(trainers); t++)
    {
        u32 starterSlot = GetRunTrainer(trainers[t])->partySize - 1;
        VarSet(VAR_RUN_RULE_DIFFICULTY, RUN_TRAINER_NORMAL);
        u16 base = GetRunTrainer(trainers[t])->party[starterSlot].species;
        if (randomized)
        {
            EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], trainers[t]));
            base = GetMonData(&gParties[B_TRAINER_OPPONENT_A][starterSlot], MON_DATA_SPECIES);
        }
        VarSet(VAR_RUN_RULE_DIFFICULTY, difficulty);
        EXPECT(CreateRunTrainerParty(gParties[B_TRAINER_OPPONENT_A], trainers[t]));
        u16 raised = GetMonData(&gParties[B_TRAINER_OPPONENT_A][starterSlot], MON_DATA_SPECIES);
        if (!randomized)
        {
            EXPECT_EQ(raised, finals[t]);
            continue;
        }
        const struct Evolution *evolutions = GetSpeciesEvolutions(base);
        u32 eligible = 0;
        bool32 evolved = FALSE;
        for (u32 i = 0; evolutions != NULL && evolutions[i].method != EVOLUTIONS_END; i++)
        {
            if (IsRandomizerSpeciesEligible(evolutions[i].targetSpecies))
            {
                eligible++;
                evolved |= evolutions[i].targetSpecies == raised;
            }
        }
        if (eligible)
            EXPECT(evolved);
        else
            EXPECT_EQ(raised, base);
    }
}
