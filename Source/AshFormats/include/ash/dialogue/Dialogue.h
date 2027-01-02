// Dialogue: DIAL topics and their INFO responses, merged across the load order, plus the response
// filter used at runtime. Spec: spec/dialogue.md.
//
// No game state lives here. The runtime answers filter queries through DialogueContext.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "ash/esm/EsmFile.h"

namespace ash::dialogue {

// DIAL DATA byte (spec §2).
enum class TopicType : uint8_t { Topic = 0, Voice = 1, Greeting = 2, Persuasion = 3, Journal = 4 };
ASH_API const char* topicTypeName(TopicType t);

// SCVR byte 1 (spec §4.2). The value is the ASCII character in the file.
enum class ConditionKind : char {
    Function = '1',
    Global = '2',
    Local = '3',
    Journal = '4',
    Item = '5',
    Dead = '6',
    NotId = '7',
    NotFaction = '8',
    NotClass = '9',
    NotRace = 'A',
    NotCell = 'B',
    NotLocal = 'C',
};

// SCVR byte 4 (spec §4.3).
enum class CompareOp : uint8_t { Equal = 0, NotEqual, Greater, GreaterEqual, Less, LessEqual };
ASH_API const char* compareOpSymbol(CompareOp op);
ASH_API bool compare(CompareOp op, double lhs, double rhs);

// Function codes for ConditionKind::Function (SCVR bytes 2-3, two decimal digits; spec §4.4).
// Names follow the Construction Set's function list; see the spec for which are observed.
namespace fn {
enum : uint8_t {
    ReactionLow = 0,
    ReactionHigh = 1,
    RankRequirement = 2,
    Reputation = 3,
    HealthPercent = 4,
    PcReputation = 5,
    PcLevel = 6,
    PcHealthPercent = 7,
    PcMagicka = 8,
    PcFatigue = 9,
    PcStrength = 10,
    PcSkillFirst = 11,  // 11..37: PC skill, code - 11 = skill index (Block = 0 ... Hand To Hand = 26)
    PcSkillLast = 37,
    PcSex = 38,
    PcExpelled = 39,
    PcCommonDisease = 40,
    PcBlightDisease = 41,
    PcClothingModifier = 42,
    PcCrimeLevel = 43,
    SameSex = 44,
    SameRace = 45,
    SameFaction = 46,
    FactionRankDifference = 47,
    Detected = 48,
    Alarmed = 49,
    Choice = 50,
    PcIntelligence = 51,
    PcWillpower = 52,
    PcAgility = 53,
    PcSpeed = 54,
    PcEndurance = 55,
    PcPersonality = 56,
    PcLuck = 57,
    PcCorprus = 58,
    Weather = 59,
    PcVampire = 60,
    Level = 61,
    Attacked = 62,
    TalkedToPc = 63,
    PcHealth = 64,
    CreatureTarget = 65,
    FriendHit = 66,
    Fight = 67,
    Hello = 68,
    Alarm = 69,
    Flee = 70,
    ShouldAttack = 71,
    Werewolf = 72,
    PcWerewolfKills = 73,
    Count = 74,
};
}  // namespace fn
// Display name of a function code ("PC Sex"), or "" if out of range.
ASH_API const char* functionName(uint8_t code);

// One filter condition: an SCVR string plus the INTV or FLTV that follows it.
struct Condition {
    uint8_t slot = 0;                       // SCVR byte 0: '0'..'5', the row in the editor
    ConditionKind kind = ConditionKind::Function;
    uint8_t function = 0;                   // Function kind only
    char varType = 0;                       // Global/Local/NotLocal: 's', 'l' or 'f'; 0 otherwise
    CompareOp op = CompareOp::Equal;
    std::string name;                       // variable / journal / item / ID / faction / class / race / cell
    bool isFloat = false;                   // FLTV rather than INTV
    int32_t intValue = 0;
    float floatValue = 0.0f;

    double value() const { return isFloat ? double(floatValue) : double(intValue); }
    bool isNegated() const;                 // NotId .. NotLocal
};

// Parses an SCVR payload (5 + name bytes, no terminator). The value is set separately.
ASH_API bool decodeCondition(std::string_view scvr, Condition& out, std::string* err = nullptr);
// Inverse of decodeCondition (used for round-trip tests).
ASH_API std::string encodeCondition(const Condition& c);

// One INFO record (spec §3).
struct Response {
    std::string id;     // INAM
    std::string prev;   // PNAM as stored in the record that last defined it
    std::string next;   // NNAM as stored
    TopicType type = TopicType::Topic;  // DATA u32 at 0 (copy of the topic type)
    int32_t disposition = 0;            // DATA i32 at 4: minimum disposition, or journal index
    int8_t npcRank = -1;                // DATA byte 8; -1 = any
    int8_t gender = -1;                 // DATA byte 9; 0 male, 1 female, -1 any
    int8_t pcRank = -1;                 // DATA byte 10; -1 = any
    uint8_t dataUnknown = 0;            // DATA byte 11; 0 in all masters

    std::string actor;      // ONAM: speaker NPC/creature ID
    std::string race;       // RNAM
    std::string cls;        // CNAM
    std::string faction;    // FNAM (see spec: "FFFF")
    std::string cell;       // ANAM
    std::string pcFaction;  // DNAM
    std::string sound;      // SNAM: path below Sound\ (voice files)
    std::string text;       // NAME (Windows-1252, unconverted)
    std::string result;     // BNAM: result script source, kept as text
    bool questName = false;      // QSTN
    bool questFinished = false;  // QSTF
    bool questRestart = false;   // QSTR
    std::vector<Condition> conditions;

    uint32_t recordFlags = 0;
    bool deleted = false;    // DELE subrecord present (none in the masters; U)
    uint16_t sourceFile = 0; // load-order index of the file that last defined it
    uint16_t firstFile = 0;  // ... and of the one that had it first

    int32_t journalIndex() const { return disposition; }
};

// Decodes one INFO record. Unknown subrecords are an error (they would be data we drop).
ASH_API bool decodeResponse(const esm::Record& r, Response& out, std::string* err = nullptr);

struct Topic {
    std::string id;              // as spelled by the first file that defined it
    TopicType type = TopicType::Topic;
    std::vector<Response> responses;  // final order for the load order
    std::vector<uint16_t> sourceFiles;  // files with a DIAL for this topic, in load order

    // Journal topics.
    ASH_API const Response* questNameEntry() const;
    ASH_API const Response* journalEntry(int32_t index) const;
};

// Counters filled while merging (spec §5).
struct MergeStats {
    size_t topicsAdded = 0, topicsReopened = 0, topicTypeChanged = 0;
    size_t infosAdded = 0, infosReplaced = 0, infosDeleted = 0, infosMoved = 0;
    size_t placedByPrev = 0, placedAtFront = 0, placedByNext = 0, placedAtEnd = 0;
    size_t infoWithoutTopic = 0;
};

// Result of checking a topic's final order against the PNAM/NNAM stored in each response.
struct ChainCheck {
    size_t links = 0;         // adjacent pairs checked
    size_t prevMismatch = 0;  // response whose stored PNAM is not its actual predecessor
    size_t nextMismatch = 0;  // response whose stored NNAM is not its actual successor
    size_t dangling = 0;      // PNAM/NNAM naming an ID not in the topic
    size_t duplicates = 0;    // the same INAM twice
};

class ASH_API DialogueDatabase {
public:
    // How an INFO that replaces an existing one (same INAM) is positioned (spec §5.3).
    enum class OverridePlacement {
        KeepPosition,    // replace in place
        FollowPrevious,  // move after its PNAM when that differs from the current predecessor
        Merge,           // move only past lines its file knew of: its own and its masters'
    };

    explicit DialogueDatabase(OverridePlacement p = OverridePlacement::Merge) : placement_(p) {}

    // Merges a file's DIAL/INFO records; fileIndex is its load-order position.
    // False if something in it made no sense: that alone is left out, `err` says how much and the first of it.
    bool addFile(const esm::EsmFile& file, uint16_t fileIndex, std::string& err);

    // A line of this game's own, after all that the files have for the topic.
    void addOwn(std::string_view topic, Response r);

    const Topic* find(std::string_view id) const;
    const std::vector<Topic>& topics() const { return topics_; }
    const MergeStats& stats() const { return stats_; }

    ChainCheck check(const Topic& t) const;

private:
    Topic& topicFor(std::string_view id, TopicType type, uint16_t fileIndex);
    void place(Topic& t, Response&& r);
    void follow(Topic& t, const std::string& id);
    void settle(Topic* t);

    OverridePlacement placement_;
    std::vector<Topic> topics_;
    std::vector<std::string> names_;   // of the files, lower-cased, by index
    std::vector<char> known_;          // by file: does the one being read know it
    std::vector<std::string> waiting_; // the lines this file has for the topic being read
    std::unordered_map<std::string, size_t> index_;  // lower-cased ID -> topics_ index
    MergeStats stats_;
};

// ---- Runtime filter --------------------------------------------------------------------------

// Everything a response filter asks of the game. IDs are compared case-insensitively by the caller
// of these functions, so implementations may return any spelling.
class ASH_API DialogueContext {
public:
    virtual ~DialogueContext() = default;

    // The speaker.
    virtual std::string speakerId() const = 0;
    virtual std::string speakerRace() const = 0;
    virtual std::string speakerClass() const = 0;
    virtual std::string speakerFaction() const = 0;   // "" if none
    virtual int speakerRank() const = 0;              // rank in speakerFaction(); -1 if none
    virtual bool speakerFemale() const = 0;
    // Display name of the speaker's cell: CELL NAME, else (unnamed exterior) the region name, else the
    // GMST sDefaultCellname (spec §3.3).
    virtual std::string speakerCell() const = 0;
    virtual int disposition() const = 0;              // speaker's disposition towards the player
    // Local variable of the speaker's script. False if the speaker has no such variable.
    virtual bool speakerLocal(std::string_view name, double& value) const = 0;

    // The player.
    virtual bool playerInFaction(std::string_view faction) const = 0;
    virtual int playerRank(std::string_view faction) const = 0;  // -1 if not a member
    virtual int itemCount(std::string_view itemId) const = 0;    // in the player's inventory

    // World.
    virtual int journalIndex(std::string_view questId) const = 0;
    virtual int deadCount(std::string_view actorId) const = 0;
    // Global variable. False if no such global.
    virtual bool global(std::string_view name, double& value) const = 0;
    // Value of a Function-kind condition (fn::*). Return false if unsupported: the condition fails.
    virtual bool function(uint8_t code, double& value) const = 0;
};

// Why a response was rejected (for debugging and tests).
enum class Reject : uint8_t {
    None, Actor, Race, Class, Faction, NpcRank, Cell, PcFaction, PcRank, Gender, Disposition, Condition, Deleted,
};

// True if every filter of the response passes. `failedCondition` receives the condition index.
ASH_API bool matches(const Response& r, const DialogueContext& ctx, Reject* why = nullptr, size_t* failedCondition = nullptr);
ASH_API bool conditionPasses(const Condition& c, const DialogueContext& ctx);

// First response of a non-journal topic whose filters all pass, in merged order; null if none.
ASH_API const Response* selectResponse(const Topic& topic, const DialogueContext& ctx);

}  // namespace ash::dialogue
