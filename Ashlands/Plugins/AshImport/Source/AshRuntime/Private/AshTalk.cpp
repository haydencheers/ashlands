#include "AshTalk.h"

using ash::social::Manner;
using ash::social::Temper;

namespace
{
// {He}, {he}, {his}, {him}: as they are.
struct FTemper
{
	const TCHAR* Look[2];
	const TCHAR* Hint;
	const TCHAR* Good[3];
	const TCHAR* Even;
	const TCHAR* Bad[3];
};

const FTemper GTempers[ash::social::kTempers] = {
	// Plain
	{{TEXT("{He} looks at you as one looks at any stranger."), TEXT("{He} waits, neither glad nor sorry that you came.")},
		TEXT("Nothing to hide and nothing to prove: be straight with {him}."),
		{TEXT("\"Well. That is decent of you.\""), TEXT("\"You are all right, I think.\""), TEXT("\"Fair enough. I do not mind you.\"")},
		TEXT("\"If you say so.\""),
		{TEXT("\"Was that necessary?\""), TEXT("\"I do not care for your tone.\""), TEXT("\"We had better leave it there.\"")}},
	// Humble
	{{TEXT("{His} hands are cracked with work, and {he} does not quite meet your eye."), TEXT("{He} has mended {his} sleeve so often that there is little sleeve left.")},
		TEXT("A coin would mean more to {him} than fine words, though nobody gives {him} those either."),
		{TEXT("\"Nobody ever says that to me. Thank you.\""), TEXT("\"Bless you. That will see us through the week.\""), TEXT("\"You are kinder than most who come by here.\"")},
		TEXT("\"Yes. As you like.\""),
		{TEXT("\"I have work to do, please.\""), TEXT("\"You people always want something.\""), TEXT("\"I may be poor, but I have ears.\"")}},
	// Timid
	{{TEXT("{He} steps back as you step closer, and glances at the door."), TEXT("{He} talks too fast and tidies things that are tidy already.")},
		TEXT("{He} would rather agree than quarrel. An offer of money only makes {him} wonder what you are after."),
		{TEXT("\"Yes. Yes, of course. Whatever you say.\""), TEXT("\"Oh. I thought you were... never mind. Good.\""), TEXT("\"There is no need for trouble. We are friends, are we not?\"")},
		TEXT("\"Ah. Ha. Quite.\""),
		{TEXT("\"I want no part in that. None.\""), TEXT("\"Please keep your voice down!\""), TEXT("\"I think I hear somebody calling me.\"")}},
	// Trader
	{{TEXT("{He} has already guessed what your boots cost."), TEXT("{He} smiles with {his} mouth and counts with {his} eyes.")},
		TEXT("Time is money here. So is money."),
		{TEXT("\"Now we understand each other.\""), TEXT("\"A pleasure. You may come again.\""), TEXT("\"Ha! That one I shall tell my other customers.\"")},
		TEXT("\"Very nice. Were you going to buy something?\""),
		{TEXT("\"I hear that ten times a day, and it never pays the rent.\""), TEXT("\"Do you want service or not?\""), TEXT("\"There are guards within call, you know.\"")}},
	// Law
	{{TEXT("{He} stands as if somebody were inspecting {him}, and looks at your hands before your face."), TEXT("{He} hears you out with one thumb hooked into {his} belt, near the hilt.")},
		TEXT("Respect the office and come to the point; {he} has heard every joke and every threat."),
		{TEXT("\"Plainly said. I can work with that.\""), TEXT("\"Good. If everybody were like that, I could sleep.\""), TEXT("\"Move along, then. And take care of yourself.\"")},
		TEXT("\"Noted.\""),
		{TEXT("\"Say that again, slowly.\""), TEXT("\"I did not hear that. See that I do not hear it twice.\""), TEXT("\"I am on duty. Remember that.\"")}},
	// Rough
	{{TEXT("{He} looks you up and down like something {he} might have to lift."), TEXT("There is a scar through {his} eyebrow, and {he} seems fond of it.")},
		TEXT("Sweet words make {him} suspicious. Make {him} laugh, or show some spine."),
		{TEXT("\"Hah! You will do.\""), TEXT("\"You have some nerve. I like nerve.\""), TEXT("\"All right, all right. Have it your way.\"")},
		TEXT("A shrug."),
		{TEXT("\"Do I look like I want kissing?\""), TEXT("\"Try that on somebody softer.\""), TEXT("\"Careful.\"")}},
	// Noble
	{{TEXT("{He} waits for you to bow, and goes on waiting."), TEXT("Every fold of those clothes lies where it was told to lie.")},
		TEXT("{He} thinks highly of {himself} and would like company in it. Do not dream of offering {him} money."),
		{TEXT("\"How refreshing. Somebody with eyes in their head.\""), TEXT("\"You have manners. I had not expected it.\""), TEXT("\"Do go on.\"")},
		TEXT("\"Indeed.\""),
		{TEXT("\"Do I look as if I needed that?\""), TEXT("\"One does not say such things to me.\""), TEXT("\"Somebody ought to have taught you better.\"")}},
	// Devout
	{{TEXT("{He} folds {his} hands and gives you {his} whole attention, which is a little unnerving."), TEXT("{His} lips go on moving a moment after {he} has seen you.")},
		TEXT("An honest request, or a gift for those in need. Flattery is a sin, and jokes are not far off."),
		{TEXT("\"Ask, and I will help if I may.\""), TEXT("\"That will feed somebody tonight. I thank you.\""), TEXT("\"You speak from the heart. That is rare.\"")},
		TEXT("\"May you find what you seek.\""),
		{TEXT("\"Vanity. I have no use for it.\""), TEXT("\"Some things are not to be laughed at.\""), TEXT("\"I shall pray for you. You seem to need it.\"")}},
	// Learned
	{{TEXT("There is ink on {his} fingers and, for some reason, on {his} ear."), TEXT("{He} finishes a thought before {he} notices that you are there.")},
		TEXT("Admire {his} work, or ask {him} a real question. {He} cannot be bought and thinks little of people who try."),
		{TEXT("\"You have heard of that? Well! Sit down, sit down.\""), TEXT("\"An excellent question. Hardly anybody asks it.\""), TEXT("\"At last, somebody one can talk to.\"")},
		TEXT("\"Hm? Yes, no doubt.\""),
		{TEXT("\"I had taken you for somebody of sense.\""), TEXT("\"You are standing in my light.\""), TEXT("\"How very tiresome.\"")}},
	// Merry
	{{TEXT("{He} grins at you as if you had already said something funny."), TEXT("{He} hums under {his} breath and taps the time with one foot.")},
		TEXT("{He} likes a good laugh better than anything, and will not thank you for a long face."),
		{TEXT("\"Oh, that is good. That is very good!\""), TEXT("\"Come by more often, will you?\""), TEXT("\"I knew I would like you.\"")},
		TEXT("\"Ah, so serious.\""),
		{TEXT("\"And here I was having a nice day.\""), TEXT("\"There is no call for that.\""), TEXT("\"You must be fun at weddings.\"")}},
	// Ashlander
	{{TEXT("{He} says nothing and lets you see that {he} says nothing."), TEXT("{His} eyes are narrowed from years of ash and wind, and they do not leave you.")},
		TEXT("Say who you are and what you want. {He} despises threats and does not trust those who clown."),
		{TEXT("\"You speak like one of the people. Good.\""), TEXT("\"That was said with respect. I have heard it.\""), TEXT("\"It may be that not all outlanders are fools.\"")},
		TEXT("\"Words. The wind has those too.\""),
		{TEXT("\"Outlander manners.\""), TEXT("\"The ash has covered better than you.\""), TEXT("\"A child would know not to say that.\"")}},
};

const TCHAR* const GSay[ash::social::kManners][5] = {
	// Praise
	{TEXT("\"I have heard people speak well of you, and now I see why.\""), TEXT("\"You do that better than anybody I have met.\""), TEXT("\"This place would be poorer without you.\""),
		TEXT("\"I wish I had your patience.\""), TEXT("\"You carry yourself well. One notices.\"")},
	// Joke
	{TEXT("\"A guar walks into a tradehouse. 'We do not serve guar here.' 'Good,' says the guar.\""), TEXT("\"I asked a cliff racer the way. It showed me the way out.\""),
		TEXT("\"They told me the food here was to die for. I see they meant it.\""), TEXT("\"How many wizards to light a candle? None. They argue in the dark.\""), TEXT("\"I would tell you the one about the mudcrab, but it goes sideways.\"")},
	// Ask
	{TEXT("\"I will be plain with you: I could use your good will.\""), TEXT("\"I am a stranger here, and I would like us to get along.\""), TEXT("\"Would you hear me out? I will not take long.\""),
		TEXT("\"I need help, and I would rather ask than pretend.\""), TEXT("\"Tell me what you think. I would like to know.\"")},
	// Threat
	{TEXT("\"It would be a pity if we two fell out.\""), TEXT("\"Look at me. Now think again.\""), TEXT("\"I have buried people who were ruder and stronger.\""),
		TEXT("\"I ask nicely once.\""), TEXT("\"You do not want me as an enemy.\"")},
	// Coin
	{TEXT("Put a few coins down and say nothing about them."), TEXT("\"For your trouble.\""), TEXT("\"You dropped this, I think.\""), TEXT("\"Have a drink on me.\""), TEXT("\"A small gift, with nothing asked for it.\"")},
};

FString As(const TCHAR* Line, bool bShe)
{
	FString Out(Line);
	Out.ReplaceInline(TEXT("{himself}"), bShe ? TEXT("herself") : TEXT("himself"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("{He}"), bShe ? TEXT("She") : TEXT("He"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("{he}"), bShe ? TEXT("she") : TEXT("he"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("{His}"), bShe ? TEXT("Her") : TEXT("His"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("{his}"), bShe ? TEXT("her") : TEXT("his"), ESearchCase::CaseSensitive);
	Out.ReplaceInline(TEXT("{him}"), bShe ? TEXT("her") : TEXT("him"), ESearchCase::CaseSensitive);
	return Out;
}
}

FString AshTalk::Look(Temper Of, bool bShe, int32 Seed) { return As(GTempers[int32(Of)].Look[Seed % 2], bShe); }
FString AshTalk::Hint(Temper Of, bool bShe) { return As(GTempers[int32(Of)].Hint, bShe); }
FString AshTalk::Say(Manner How, int32 Seed) { return GSay[int32(How)][(Seed + int32(How)) % 5]; }
FString AshTalk::Answer(Temper Of, int32 Taken, int32 Seed)
{
	const FTemper& T = GTempers[int32(Of)];
	return Taken > 0 ? T.Good[Seed % 3] : Taken < 0 ? T.Bad[Seed % 3] : As(T.Even, false);
}
