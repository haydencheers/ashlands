// Dialogue session: what the conversation window shows. Picks greetings and responses, lists topics,
// substitutes %Name tokens, finds topic hyperlinks, and reads journal entries. Spec: spec/dialogue.md §9.
//
// No game state lives here. The game supplies a DialogueContext (filters) and a TextVariables
// (substitution values), runs the result scripts, and keeps the player's known topics.
#pragma once

#include "ash/Export.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"

namespace ash::dialogue {

// A topic hyperlink: byte offsets into the substituted (UTF-8) text, and the topic ID as in the database.
struct TextSpan {
    size_t begin = 0, end = 0;
    std::string topic;
};

// One shown response.
struct Line {
    const Response* response = nullptr;  // null: nothing matched
    std::string topic;                   // topic ID it came from, as spelled in the database
    std::string text;                    // after substitution, UTF-8 (converted from Windows-1252)
    std::vector<TextSpan> links;         // topic hyperlinks in text (topics that exist; longest match wins)
    std::string result;                  // BNAM result script to run (empty if none), unchanged
};

// Values for %Name substitutions (spec §9.5); the game implements it. Return UTF-8.
class ASH_API TextVariables {
public:
    virtual ~TextVariables() = default;
    // name: without % or ^, lower case ("pcname", "faction", a global such as "crimegoldturnin",
    // or for ^ a key binding name such as "actionactivate"). False if unknown: the token is left as is.
    virtual bool value(std::string_view name, std::string& out) const = 0;
};

// A TextVariables answering from a table, then from global variables of a WorldDatabase (their
// stored starting values; a running game supplies current values instead). Mainly for tools and tests.
class ASH_API MapTextVariables : public TextVariables {
public:
    void set(std::string_view name, std::string value);
    void setGlobals(const esm::WorldDatabase* world) { world_ = world; }
    bool value(std::string_view name, std::string& out) const override;
    // How a global's value is written: whole numbers without a fraction, others with "%g" (U).
    static std::string formatGlobal(float v);

private:
    std::map<std::string, std::string> values_;  // lower-cased name -> value
    const esm::WorldDatabase* world_ = nullptr;
};

// A DialogueContext that answers the Choice function (fn::Choice, SCVR "x150" ...) with a fixed
// value and forwards everything else. After a result script calls `Choice "text" n ...` and the player
// picks option n, the game asks the SAME topic again through this wrapper (spec §9.4).
class ASH_API ChoiceContext : public DialogueContext {
public:
    ChoiceContext(const DialogueContext& base, int choice) : base_(base), choice_(choice) {}
    ChoiceContext(const ChoiceContext&) = delete;
    ChoiceContext& operator=(const ChoiceContext&) = delete;

    std::string speakerId() const override { return base_.speakerId(); }
    std::string speakerRace() const override { return base_.speakerRace(); }
    std::string speakerClass() const override { return base_.speakerClass(); }
    std::string speakerFaction() const override { return base_.speakerFaction(); }
    int speakerRank() const override { return base_.speakerRank(); }
    bool speakerFemale() const override { return base_.speakerFemale(); }
    std::string speakerCell() const override { return base_.speakerCell(); }
    int disposition() const override { return base_.disposition(); }
    bool speakerLocal(std::string_view name, double& value) const override { return base_.speakerLocal(name, value); }
    bool playerInFaction(std::string_view faction) const override { return base_.playerInFaction(faction); }
    int playerRank(std::string_view faction) const override { return base_.playerRank(faction); }
    int itemCount(std::string_view itemId) const override { return base_.itemCount(itemId); }
    int journalIndex(std::string_view questId) const override { return base_.journalIndex(questId); }
    int deadCount(std::string_view actorId) const override { return base_.deadCount(actorId); }
    bool global(std::string_view name, double& value) const override { return base_.global(name, value); }
    bool function(uint8_t code, double& value) const override;

private:
    const DialogueContext& base_;
    int choice_;
};

// One option of a `Choice "text" n ...` call.
struct ChoiceOption {
    std::string text;  // as written (Windows-1252)
    int value = 0;
};
// Reads the Choice options from a result script's source text (the last Choice call wins). A
// convenience for tools and tests: the game gets the same arguments from the script VM.
ASH_API std::vector<ChoiceOption> parseChoices(std::string_view resultScript);

class ASH_API Session {
public:
    Session(const DialogueDatabase& db, const esm::WorldDatabase& world);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // First matching response of "Greeting 0", then "Greeting 1" ... "Greeting 9" (spec §9.1).
    // Without vars the text is converted to UTF-8 but not substituted.
    Line greeting(const DialogueContext& ctx, const TextVariables* vars = nullptr) const;
    // Known topics (type Topic) the speaker has a matching response for, without duplicates, sorted
    // case-insensitively by ID (spec §9.2). IDs as spelled in the database.
    std::vector<std::string> availableTopics(const std::vector<std::string>& known, const DialogueContext& ctx) const;
    // The response to a topic; Line::response is null if the topic is missing or nothing matched.
    Line respond(std::string_view topic, const DialogueContext& ctx, const TextVariables* vars = nullptr) const;
    // Voice / Persuasion / service topics by ID ("Hello", "Idle", "Attack", "Hit", "Flee",
    // "Admire Success", "Info Refusal", "Service Refusal", ...). Same as respond.
    Line special(std::string_view topicId, const DialogueContext& ctx, const TextVariables* vars = nullptr) const;
    // The same topic asked again after the player picked Choice option n (spec §9.4).
    Line choose(std::string_view topic, int choice, const DialogueContext& ctx, const TextVariables* vars = nullptr) const;

    // Replaces %Name and ^Name tokens (spec §9.5). Encoding-neutral: the tokens are ASCII. A token is
    // the longest run of letters, digits and '_' after the sign; if vars doesn't know it, its longest
    // known prefix is used and the rest kept ("%PCRaces" = %PCRace + "s"). Unknown tokens stay as is.
    std::string substitute(std::string_view text, const TextVariables& vars) const;
    // Hyperlinks to Topic-type topics: case-insensitive, whole words, longest topic first (spec §9.3).
    std::vector<TextSpan> findLinks(std::string_view text) const;
    // The same for a line as written: words between '@' and '#' are links by the writer's hand. The two signs are taken
    // out of the text; a mark that names no topic is plain text.
    std::vector<TextSpan> takeMarks(std::string& text) const;

    // Journal (spec §6, §9.6). Text is UTF-8; substituted when vars is given.
    std::string journalText(std::string_view quest, int index, const TextVariables& vars) const;
    std::string journalText(std::string_view quest, int index) const;
    std::string questName(std::string_view quest) const;  // "" if none (Morrowind.esm alone has none)
    bool questFinished(std::string_view quest, int index) const;

    // Rank name for %Rank / %PCRank / %NextPCRank: FACT RNAM, UTF-8; "" if out of range.
    std::string rankName(std::string_view faction, int rank) const;
    const DialogueDatabase& database() const { return db_; }
    const esm::WorldDatabase& world() const { return world_; }

private:
    Line makeLine(const Topic* topic, const Response* r, const TextVariables* vars) const;

    const DialogueDatabase& db_;
    const esm::WorldDatabase& world_;
    // Lower-cased names of Topic-type topics, with their database spelling; grouped by first byte and
    // sorted longest first.
    struct LinkTopic {
        std::string lower;
        const Topic* topic = nullptr;
    };
    std::vector<LinkTopic> linkTopics_[256];
};

}  // namespace ash::dialogue
