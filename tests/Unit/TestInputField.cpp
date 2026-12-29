// Text that a player types into an InputField: what happens to it, and who hears of it.
#include "Engine/Core/Text.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Player/Recording.h"
#include "ScriptFixture.h"

#include <algorithm>
#include <format>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("InputField");

namespace
{

// "ab|cd" and "a[bc|d" and "a|bc]d": the caret, and where what is selected ends.
std::string Tell(std::string text, const TextCaret& caret)
{
	if (!caret.HasSelection())
		return text.insert(caret.At, "|");
	const bool isBack = caret.At < caret.Anchor;
	return text.insert(caret.Last(), isBack ? "]" : "|").insert(caret.First(), isBack ? "|" : "[");
}

std::string Typed(std::string text, TextCaret caret, std::string_view typed, const InputField& field = {})
{
	const bool isChanged = Insert(text, caret, typed, field);
	return (isChanged ? "" : "no ") + Tell(text, caret);
}

std::vector<size_t> PlacesIn(std::string_view text)
{
	std::vector<size_t> places = {0};
	while (places.back() < text.size())
		places.push_back(NextPlace(text, places.back()));
	return places;
}

struct Written : Scripted
{
	Written()
	{
		Settings.Input.Actions = {{.Name = "Shoot", .Bindings = {{InputControl::MouseLeft}}},
			{.Name = "Jump", .Bindings = {{InputControl::Space}}}, {.Name = "Left", .Bindings = {{InputControl::A}}},
			{.Name = "Save", .Bindings = {{InputControl::F5}}}};
		Hud = AddCanvas("Hud");
	}
	Entity AddCanvas(const std::string& name, const Canvas& canvas = {.Size = {1000, 500}})
	{
		const Entity entity = Scene.Create(name);
		Scene.Add(entity, canvas);
		return entity;
	}
	// 200 x 50, with 10 units of Padding: letters are from 110 to 290.
	Entity AddField(
		const std::string& name, Entity parent, vec2 at, InputField field = {}, const std::string& text = "")
	{
		const Entity entity = Scene.Create(name, parent);
		field.Padding = {10, 5};
		Scene.Add(entity, Box{.Position = at, .Size = {200, field.IsMultiline ? 100.0f : 50.0f}});
		Scene.Add(entity, Label{.Text = text, .Size = 20, .Place = TextPlace::Middle});
		Scene.Add(entity, field);
		return entity;
	}
	Entity AddButton(const std::string& name, Entity parent, vec2 at, const Button& button = {})
	{
		const Entity entity = Scene.Create(name, parent);
		Scene.Add(entity, Box{.Position = at, .Size = {100, 50}});
		Scene.Add(entity, button);
		return entity;
	}
	void Begin()
	{
		Play();
		Ui().SetPixels({1000, 500});
		Step();
	}
	InterfacePlay& Ui() { return Game->Interface(); }
	void Point(vec2 at) { Game->Push({.Pointer = at}); }
	void Send(InputControl control, float value) { Game->Push({control, value}); }
	void Tap(InputControl control)
	{
		Send(control, 1);
		Send(control, 0);
	}
	void With(InputControl held, InputControl control)
	{
		Send(held, 1);
		Tap(control);
		Send(held, 0);
	}
	void ClickAt(vec2 at)
	{
		Point(at);
		Tap(InputControl::MouseLeft);
	}
	void Write(std::string_view text) // As a keyboard says it: a letter at a time.
	{
		for (size_t at = 0; at < text.size();)
			Game->Push({.Character = NextCharacter(text, at)});
	}
	using Scripted::Write;
	std::string TextOf(Entity field) const { return Game->Content().TryGet<Label>(Playing(field))->Text; }
	std::string Focused() { return Ui().Focused() == Entity::None ? "" : Game->Content().NameOf(Ui().Focused()); }
	// The one that is typed into, as Tell says it, from where it is drawn.
	std::string Seen()
	{
		const BoxPlace* const box = Ui().Layout().Find(Ui().Focused());
		if (!box || !box->Field->Caret)
			return "nothing";
		const auto byteAt = [&](float x)
		{
			const float y = box->Field->Caret->Low.y + box->Field->Caret->Size.y / 2;
			return size_t(box->StopAt(box->Place(vec2(x, y)))->Byte);
		};
		const size_t caret = byteAt(box->Field->Caret->Low.x + box->Field->Caret->Size.x / 2);
		TextCaret found{caret, caret};
		if (!box->Field->Selected.empty())
		{
			const FieldPlace::Part& part = box->Field->Selected.front();
			const size_t first = byteAt(part.Low.x), last = byteAt(part.Low.x + part.Size.x);
			found.Anchor = first == caret ? last : first;
		}
		return Tell(box->Writing->Text, found);
	}
	bool Did(const char* action) const { return Game->Input().Find(action)->WasPressed; }

	Entity Hud = Entity::None;
};

} // namespace

// --- the text by itself ---

TEST_CASE("What is seen as one sign is passed and removed as one")
{
	const std::string accent = "e\xcc\x81", family = "\U0001F468\u200D\U0001F469\u200D\U0001F467",
					  thumb = "\U0001F44D\U0001F3FD", heart = "\u2764\uFE0F",
					  flags = "\U0001F1EB\U0001F1F7\U0001F1E9\U0001F1EA";
	using Places = std::vector<size_t>;
	CHECK(PlacesIn("a\u00e9\U0001F600b") == Places{0, 1, 3, 7, 8});
	CHECK(PlacesIn(accent + "x") == Places{0, 3, 4});
	CHECK(PlacesIn(family + thumb + heart) ==
		  Places{0, family.size(), family.size() + thumb.size(), family.size() + thumb.size() + heart.size()});
	CHECK(PlacesIn(flags) == Places{0, 8, 16});
	CHECK(PlacesIn(flags.substr(0, 12)) == Places{0, 8, 12}); // One and a half.
	for (const std::string& text :
		{"a\u00e9\U0001F600b" + accent + family + thumb, flags + "a" + flags, "a\n\n" + accent})
	{
		CAPTURE(text);
		const Places places = PlacesIn(text);
		CHECK_EQ(CountSigns(text), places.size() - 1);
		for (size_t i = 1; i < places.size(); i++)
			CHECK_EQ(PreviousPlace(text, places[i]), places[i - 1]);
	}
	CHECK_EQ(PreviousPlace("abc", 0), 0);
	CHECK_EQ(NextPlace("abc", 3), 3);
	CHECK_EQ(PreviousPlace("", 0), 0);
}

TEST_CASE("From word to word")
{
	const std::string text = "One, two  three.x";
	std::vector<size_t> on = {0}, back = {text.size()};
	while (on.back() < text.size())
		on.push_back(NextWord(text, on.back()));
	while (back.back() > 0)
		back.push_back(PreviousWord(text, back.back()));
	using Places = std::vector<size_t>;
	CHECK(on == Places{0, 3, 5, 10, 15, 16, 17});
	CHECK(back == Places{17, 16, 15, 10, 5, 3, 0});
	CHECK(WordAt(text, 6) == std::pair<size_t, size_t>{5, 8});
	CHECK(WordAt(text, 5) == std::pair<size_t, size_t>{5, 8});
	CHECK(WordAt(text, 9) == std::pair<size_t, size_t>{8, 10});
	CHECK(WordAt(text, 17) == std::pair<size_t, size_t>{16, 17}); // Behind the last one.
	CHECK(WordAt("a b\nc", 3) == std::pair<size_t, size_t>{2, 3});
	CHECK(WordAt("a\n\nb", 2) == std::pair<size_t, size_t>{2, 2});
	CHECK(WordAt("", 0) == std::pair<size_t, size_t>{0, 0});
}

TEST_CASE("A field takes only what fits into it")
{
	using enum InputContent;
	CHECK_EQ(Typed("", {}, "a"), "a|");
	CHECK_EQ(Typed("ad", {1, 1}, "bc"), "abc|d");
	CHECK_EQ(Typed("axxd", {3, 1}, "bc"), "abc|d");
	CHECK_EQ(Typed("ad", {99, 1}, "b"), "ab|"); // Somebody else has made it shorter.
	CHECK_EQ(Typed("a", {1, 1}, "\x01\x7f\t\xff"), "a \uFFFD|");
	CHECK_EQ(Typed("a", {1, 1}, "\x01"), "no a|");
	CHECK_EQ(Typed("ab", {2, 0}, ""), "no [ab|");

	CHECK_EQ(Typed("", {}, "one\r\ntwo\rthree\n"), "one two three|");
	CHECK_EQ(Typed("", {}, "one\r\ntwo\rthree\n", {.IsMultiline = true}), "one\ntwo\nthree\n|");

	CHECK_EQ(Typed("", {}, "-1x2.5", {.ContentType = Integer}), "-125|");
	CHECK_EQ(Typed("12", {1, 1}, "-", {.ContentType = Integer}), "no 1|2");
	CHECK_EQ(Typed("12", {}, "-", {.ContentType = Integer}), "-|12");
	CHECK_EQ(Typed("-12", {}, "3", {.ContentType = Integer}), "no |-12"); // Nothing goes before the sign.
	CHECK_EQ(Typed("-12", {1, 0}, "-3", {.ContentType = Integer}), "-3|12");
	CHECK_EQ(Typed("[x", {2, 0}, "x", {.ContentType = Integer}), "no [[x|"); // What is selected stays then.
	CHECK_EQ(Typed("", {}, "1,5.2", {.ContentType = Decimal}), "1.52|");
	CHECK_EQ(Typed("1.5", {0, 0}, ".", {.ContentType = Decimal}), "no |1.5");
	CHECK_EQ(Typed("", {}, "A-1 \u00e9_z\n9", {.ContentType = Alphanumeric}), "A1z9|");
	CHECK_EQ(Typed("", {}, "p\u00e4ss w", {.ContentType = Password}), "p\u00e4ss w|");

	CHECK_EQ(Typed("abc", {3, 3}, "defg", {.MaxLength = 5}), "abcde|");
	CHECK_EQ(Typed("abc", {1, 1}, "xyz", {.MaxLength = 4}), "ax|bc");
	CHECK_EQ(Typed("abcd", {4, 4}, "x", {.MaxLength = 4}), "no abcd|");
	CHECK_EQ(Typed("abcd", {4, 2}, "xyz", {.MaxLength = 4}), "abxy|");
	CHECK_EQ(Typed("abcdef", {6, 6}, "x", {.MaxLength = 4}), "no abcdef|");     // A script may write more.
	CHECK_EQ(Typed("abce", {4, 4}, "\u0301", {.MaxLength = 4}), "abce\u0301|"); // Makes nothing longer.
	CHECK_EQ(Typed("", {}, "\U0001F1EB\U0001F1F7\U0001F44D\U0001F3FDx", {.MaxLength = 2}),
		"\U0001F1EB\U0001F1F7\U0001F44D\U0001F3FD|");

	std::string text(s_LongestText - 2, 'a');
	TextCaret caret{text.size(), text.size()};
	CHECK(Insert(text, caret, "b\u20ac", {})); // The second one has three bytes.
	CHECK_EQ(text.size(), s_LongestText - 1);
	CHECK_FALSE(Insert(text, caret, "\u20ac", {}));
	// Nor is half a family let in.
	const std::string family = "\U0001F468\u200D\U0001F469\u200D\U0001F467";
	text.resize(s_LongestText - family.size() - 5);
	caret.Put(text.size());
	CHECK(Insert(text, caret, family + family, {}));
	CHECK_EQ(text.size(), s_LongestText - 5);
	CHECK(text.ends_with(family));
}

TEST_CASE("What is seen of a password is dots, and its places can be found in them")
{
	const InputField field{.ContentType = InputContent::Password};
	const std::string text = "p\u00e4\U0001F44D\U0001F3FDs";
	const std::string shown = ShownIn(field, text);
	CHECK_EQ(shown, "\u2022\u2022\u2022\u2022");
	const std::vector<size_t> places = PlacesIn(text), dots = PlacesIn(shown);
	REQUIRE_EQ(places.size(), dots.size());
	for (size_t i = 0; i < places.size(); i++)
	{
		CHECK_EQ(ToShown(field, text, places[i]), dots[i]);
		CHECK_EQ(FromShown(field, text, dots[i]), places[i]);
	}
	CHECK_EQ(ShownIn({}, "a\nb\r"), "a b ");
	CHECK_EQ(ShownIn({.IsMultiline = true}, "a\nb"), "a\nb");
}

TEST_CASE("Every place between letters has its stop, in the line where it is seen")
{
	Scripted stage;
	const Label look{.Size = 20};
	TextBook& book = stage.Assets.Kept<TextBook>();
	const std::shared_ptr<const TextLines> lines = book.Get(look, "ab  c\n\nd", 1e9f, true);
	std::string told;
	for (const TextStop& stop : lines->Stops)
		told += std::format("{}:{} ", stop.Byte, stop.Line);
	CHECK_EQ(told, "0:0 1:0 2:0 3:0 4:0 5:0 6:1 7:2 8:2 ");
	CHECK_EQ(lines->Stops[0].X, 0);
	CHECK_EQ(lines->Stops[4].X, lines->Glyphs[2].X); // Of the c: spaces have no glyph, but they have a place.
	CHECK(lines->Stops[5].X == doctest::Approx(lines->Lines[0].Width));
	CHECK(book.Get(look, "ab", 1e9f)->Stops.empty());
	CHECK_EQ(book.Get(look, "", 1e9f, true)->Stops.size(), 1u);
	// Where a line is broken the place is at the beginning of the next one.
	const std::shared_ptr<const TextLines> broken = book.Get(look, "aaaa bbbb", 60, true);
	REQUIRE_EQ(broken->Lines.size(), 2u);
	CHECK_EQ(broken->Stops[5].Line, 1);
	CHECK_EQ(broken->Stops[5].X, 0);
	// Without a space there are two: in front of the next letter, and behind the last one.
	const std::shared_ptr<const TextLines> cut = book.Get(look, "mm-mm", 60, true);
	REQUIRE_EQ(cut->Lines.size(), 2u);
	CHECK_EQ(cut->Stops.size(), 7u);
	CHECK_EQ(cut->StopFor(3).Line, 1);
	CHECK_EQ(cut->StopFor(3).X, 0);
	CHECK_EQ(cut->StopFor(3, true).Line, 0);
	CHECK(cut->StopFor(3, true).X == doctest::Approx(cut->Lines[0].Width));
	CHECK_EQ(cut->StopFor(2, true).X, cut->StopFor(2).X);
}

TEST_CASE("A place in a text stays beside the same letters when somebody else changes the text")
{
	const auto follow = [](std::string_view old, TextCaret caret, const std::string& text)
	{
		FollowChange(caret, old, text);
		return Tell(text, caret);
	};
	const std::string smile = "\U0001F642", man = "\U0001F468\u200D", family = man + "\U0001F469\u200D\U0001F467";
	CHECK_EQ(follow("abc", {3, 3}, "abcdef"), "abc|def");
	CHECK_EQ(follow("abc", {1, 1}, "xabc"), "xa|bc");
	CHECK_EQ(follow("Hi!", {3, 3}, ""), "|");
	CHECK_EQ(follow("abcdef", {4, 4}, "xyz"), "xyz|");
	CHECK_EQ(follow("Hi :)", {5, 5}, "Hi " + smile), "Hi " + smile + "|");
	CHECK_EQ(follow("a:)b", {3, 1}, "a" + smile + "b"), "a[" + smile + "|b");
	CHECK_EQ(follow(":family: b", {8, 8}, family + " b"), family + "| b");
	CHECK_EQ(follow("\u2764", {3, 3}, "\u2764\uFE0F"), "\u2764\uFE0F|"); // Never inside of a sign,
	TextCaret inside{man.size(), man.size()};
	FollowChange(inside, man + "x", man + "X"); // but where the rest of one is still to come.
	CHECK_EQ(inside.At, man.size());

	const char* const parts[] = {"a", "b", " ", "\u0301", "\u200D", "\U0001F468", "\U0001F1E9", "\u2764", "\uFE0F"};
	std::mt19937 random(5);
	const auto make = [&]
	{
		std::string text;
		for (uint32_t i = random() % 9; i > 0; i--)
			text += parts[random() % std::size(parts)];
		return text;
	};
	for (int run = 0; run < 2000; run++)
	{
		const std::string old = make(), text = make();
		CAPTURE(old);
		CAPTURE(text);
		const std::vector<size_t> before = PlacesIn(old), after = PlacesIn(text);
		TextCaret caret{before[random() % before.size()], before[random() % before.size()]};
		FollowChange(caret, old, text);
		CHECK(std::ranges::find(after, caret.At) != after.end());
		CHECK(std::ranges::find(after, caret.Anchor) != after.end());
	}
}

TEST_CASE("No place and no end of a line is inside of what is seen as one sign")
{
	Scripted stage;
	TextBook& book = stage.Assets.Kept<TextBook>();
	const std::string accent = "e\u0301", family = "\U0001F468\u200D\U0001F469\u200D\U0001F467",
					  thumb = "\U0001F44D\U0001F3FD", flag = "\U0001F1EB\U0001F1F7";
	for (const std::string& text :
		std::initializer_list<std::string>{"a" + accent + "b", flag + flag + flag.substr(0, 4) + "x",
			family + thumb + "\n" + family, accent + accent + accent, "a\u200D" + accent, "\u0301a", family})
		for (const float width : {1e9f, 60.0f, 1.0f})
		{
			CAPTURE(text);
			CAPTURE(width);
			const std::shared_ptr<const TextLines> lines = book.Get({.Size = 20}, text, width, true);
			std::vector<size_t> found;
			for (const TextStop& stop : lines->Stops)
				if (found.empty() || found.back() != stop.Byte)
					found.push_back(stop.Byte);
			CHECK(found == PlacesIn(text));
			CHECK_EQ(lines->Lines.size(), book.Get({.Size = 20}, text, width)->Lines.size());
		}
	// What has no width and is not seen has no place of its own: it is the one in front of the next letter.
	const std::shared_ptr<const TextLines> lines = book.Get({.Size = 20}, "a\u200Eb", 1e9f, true);
	REQUIRE_EQ(lines->Stops.size(), 3u);
	CHECK_EQ(lines->StopFor(1).Byte, 4);
	CHECK_EQ(lines->StopFor(1).X, lines->Glyphs[1].X);

	std::string longest(s_LongestText - 5, 'a');
	CHECK_EQ(book.Get({.Size = 20}, longest + family, 1e9f, true)->Glyphs.size(), longest.size());
}

// --- in a game ---

TEST_CASE_FIXTURE(Written, "A click begins to type, and the game hears nothing of it until that ends")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {.Placeholder = "Your name"});
	Begin();
	CHECK(Ui().Layout().Find(Playing(name))->Field->IsPlaceholder);
	CHECK_FALSE(Ui().TakesEscape());
	Write("x"); // Nobody types yet.
	Tap(InputControl::A);
	Step();
	CHECK_EQ(TextOf(name), "");
	CHECK(Did("Left"));

	ClickAt({150, 125});
	Step();
	CHECK_EQ(Focused(), "Name");
	CHECK_FALSE(Did("Shoot"));
	CHECK(Ui().IsOverText());
	CHECK(Ui().TakesEscape());
	Tap(InputControl::A);
	Write("a");
	Tap(InputControl::Space);
	Write(" ");
	Write("\u00e9\U0001F600");
	Tap(InputControl::F5);
	Step();
	CHECK_EQ(TextOf(name), "a \u00e9\U0001F600");
	CHECK_FALSE(Did("Left"));
	CHECK_FALSE(Did("Jump"));
	CHECK(Did("Save")); // Those keys type nothing.
	const BoxPlace& box = *Ui().Layout().Find(Playing(name));
	CHECK_FALSE(box.Field->IsPlaceholder);
	CHECK(box.Field->ShowsCaret);

	// Beside it: that is the game's again, and what was typed stays.
	ClickAt({600, 300});
	Tap(InputControl::A);
	Step();
	CHECK_EQ(Focused(), "");
	CHECK_EQ(TextOf(name), "a \u00e9\U0001F600");
	CHECK(Did("Shoot"));
	CHECK(Did("Left"));
	CHECK_FALSE(Ui().IsOverText());
	CHECK_FALSE(Ui().TakesEscape());
}

TEST_CASE_FIXTURE(Written, "A key that was held before does not write, and is let go in the game")
{
	const Entity chat = AddField("Chat", Hud, {100, 100});
	Begin();
	Send(InputControl::A, 1);
	Step();
	CHECK(Game->Input().Find("Left")->IsDown);
	Write("a");
	CHECK(Ui().Focus(Playing(chat)));
	Write("aaa"); // The system repeats it.
	Step();
	CHECK_EQ(TextOf(chat), "");
	Send(InputControl::B, 1);
	Write("b");
	Send(InputControl::A, 0);
	Write("b");
	Step();
	CHECK_EQ(TextOf(chat), "bb");
	CHECK_FALSE(Game->Input().Find("Left")->IsDown);

	// The other way around: what ends the typing is not let go in the game either.
	Send(InputControl::Space, 1);
	Ui().Unfocus();
	Send(InputControl::Space, 0);
	Step();
	CHECK_FALSE(Game->Input().Find("Jump")->WasReleased);
}

TEST_CASE_FIXTURE(Written, "Enter submits, and Esc brings back what was there")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "Ada");
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	CHECK_EQ(Seen(), "[Ada|");
	Write("Bo");
	Step();
	REQUIRE_EQ(Ui().News().size(), 1u); // Two letters, but once.
	CHECK_EQ(Ui().News()[0].Text, "Bo");
	CHECK_FALSE(Ui().News()[0].IsSubmitted);
	Write("b");
	Tap(InputControl::Enter);
	Step();
	REQUIRE_EQ(Ui().News().size(), 2u);
	CHECK_EQ(Ui().News()[1].Text, "Bob");
	CHECK(Ui().News()[1].IsSubmitted);
	CHECK_EQ(Focused(), "");
	CHECK_EQ(Ui().Chosen(), Entity::None);
	Step();
	CHECK(Ui().News().empty());

	REQUIRE(Ui().Focus(Playing(name)));
	Write("Eve");
	Step();
	CHECK_EQ(TextOf(name), "Eve");
	Tap(InputControl::Escape);
	Step();
	CHECK_EQ(TextOf(name), "Bob");
	CHECK_EQ(Focused(), "");
	REQUIRE_EQ(Ui().News().size(), 1u);
	CHECK_EQ(Ui().News()[0].Text, "Bob");
	Ui().Focus(Playing(name));
	Tap(InputControl::Escape); // Nothing has changed.
	Step();
	CHECK(Ui().News().empty());
}

TEST_CASE_FIXTURE(Written, "Keys move the caret, select and remove")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "one two");
	using enum InputControl;
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	const auto after = [&](InputControl held, InputControl key)
	{
		held == Count ? Tap(key) : With(held, key);
		return Seen();
	};
	CHECK_EQ(after(Count, Left), "|one two"); // To the end of what was selected.
	CHECK_EQ(after(Count, Right), "o|ne two");
	CHECK_EQ(after(LeftShift, Right), "o[n|e two");
	CHECK_EQ(after(LeftShift, End), "o[ne two|");
	CHECK_EQ(after(Count, Right), "one two|");
	CHECK_EQ(after(LeftControl, Left), "one |two");
	CHECK_EQ(after(RightShift, Home), "|one ]two");
	CHECK_EQ(after(Count, End), "one two|");
	CHECK_EQ(after(Count, Backspace), "one tw|");
	CHECK_EQ(after(LeftControl, Backspace), "one |");
	CHECK_EQ(after(Count, Home), "|one ");
	CHECK_EQ(after(Count, Delete), "|ne ");
	CHECK_EQ(after(LeftControl, Delete), "|");
	CHECK_EQ(after(Count, Delete), "|");
	CHECK_EQ(after(Count, Backspace), "|");
	CHECK_EQ(TextOf(name), "");

	Write("abc");
	Send(LeftControl, 1); // Ctrl and Shift together.
	CHECK_EQ(after(LeftShift, Left), "|abc]");
	Send(LeftControl, 0);
	CHECK_EQ(after(Count, Delete), "|");
}

TEST_CASE_FIXTURE(Written, "A key that is held goes on after a moment")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, std::string(40, 'x'));
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	Tap(InputControl::End);
	Send(InputControl::Backspace, 1);
	CHECK_EQ(TextOf(name).size(), 39u);
	Step(20);
	CHECK_EQ(TextOf(name).size(), 39u);
	Step(30); // More than 0.4 seconds, and then 30 letters in a second.
	const size_t left = TextOf(name).size();
	CHECK(left < 33);
	CHECK(left > 20);
	Send(InputControl::Backspace, 0);
	Step(30);
	CHECK_EQ(TextOf(name).size(), left);

	// If the window loses the focus, nothing goes on.
	Send(InputControl::Backspace, 1);
	Game->ReleaseInput();
	Step(60);
	CHECK_EQ(TextOf(name).size(), left - 1);
}

TEST_CASE_FIXTURE(Written, "What is copied can be pasted, by what is printed on the keys")
{
	const Entity one = AddField("One", Hud, {100, 100}, {}, "red fox"), two = AddField("Two", Hud, {100, 200}),
				 secret = AddField("Secret", Hud, {100, 300}, {.ContentType = InputContent::Password}, "12345"),
				 fixed = AddField("Fixed", Hud, {400, 100}, {.IsReadOnly = true}, "read me");
	Clipboard clipboard;
	using enum InputControl;
	Begin();
	Ui().UseClipboard(clipboard);
	REQUIRE(Ui().Focus(Playing(one)));
	With(LeftControl, C);
	CHECK_EQ(clipboard.Read(), "red fox");
	With(LeftControl, X);
	CHECK_EQ(TextOf(one), "");
	REQUIRE(Ui().Focus(Playing(two)));
	With(LeftControl, V);
	With(LeftControl, V);
	CHECK_EQ(TextOf(two), "red foxred fox");
	With(LeftControl, A);
	CHECK_EQ(Seen(), "[red foxred fox|");
	// On a French keyboard A is where Q is on a US one.
	Tap(End);
	Send(LeftControl, 1);
	Game->Push({.Control = Q, .Value = 1, .Character = U'a'});
	Send(LeftControl, 0);
	CHECK_EQ(Seen(), "[red foxred fox|");
	// AltGr is Ctrl and Alt for Windows, and types letters.
	Tap(End);
	Send(LeftControl, 1);
	With(RightAlt, A);
	Send(LeftControl, 0);
	CHECK_EQ(Seen(), "red foxred fox|");

	REQUIRE(Ui().Focus(Playing(secret)));
	With(LeftControl, C);
	With(LeftControl, X);
	CHECK_EQ(clipboard.Read(), "red fox");
	CHECK_EQ(TextOf(secret), "12345");
	Tap(Home);
	With(LeftControl, Right); // Where its words are is a secret as well.
	CHECK_EQ(Ui().Layout().Find(Playing(secret))->Field->Typed->Stops.size(), 6u);

	REQUIRE(Ui().Focus(Playing(fixed)));
	Write("x");
	Tap(Backspace);
	With(LeftControl, V);
	With(LeftControl, C);
	CHECK_EQ(clipboard.Read(), "read me");
	With(LeftControl, X);
	CHECK_EQ(TextOf(fixed), "read me");
	CHECK_FALSE(Ui().Layout().Find(Playing(fixed))->Field->ShowsCaret);
}

TEST_CASE_FIXTURE(Written, "The mouse puts the caret between letters, and selects")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "one two");
	Begin();
	const BoxPlace box = *Ui().Layout().Find(Playing(name));
	const auto xOf = [&](size_t byte)
	{ return 110 + Assets.Kept<TextBook>().Get(*box.Writing, "one two", 1e9f, true)->Stops[byte].X; };
	ClickAt({xOf(2) + 1, 125});
	CHECK_EQ(Seen(), "on|e two");
	Step(60);
	ClickAt({105, 125});
	CHECK_EQ(Seen(), "|one two");
	Step(60);
	ClickAt({295, 125});
	CHECK_EQ(Seen(), "one two|");
	Step(60);

	Point({xOf(1), 125}); // Dragged, over the edge as well.
	Send(InputControl::MouseLeft, 1);
	Point({xOf(5), 60});
	CHECK_EQ(Seen(), "o[ne t|wo");
	Point({800, 125});
	CHECK_EQ(Seen(), "o[ne two|");
	Step();
	CHECK(Ui().IsOverText()); // The pointer keeps its shape, wherever it is.
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK_FALSE(Ui().IsOverText());
	CHECK_EQ(Focused(), "Name");
	CHECK_FALSE(Did("Shoot"));
	Point({xOf(2), 125});
	CHECK_EQ(Seen(), "o[ne two|");
	With(InputControl::LeftShift, InputControl::MouseLeft);
	CHECK_EQ(Seen(), "o[n|e two");
	Step(60);

	ClickAt({xOf(5), 125});
	ClickAt({xOf(5), 125});
	CHECK_EQ(Seen(), "one [two|");
	ClickAt({xOf(5), 125});
	CHECK_EQ(Seen(), "[one two|");
}

TEST_CASE_FIXTURE(Written, "The caret is always seen, however long the text is")
{
	const Entity name = AddField("Name", Hud, {100, 100});
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	const auto caret = [&]
	{
		const FieldPlace& field = *Ui().Layout().Find(Playing(name))->Field;
		return field.Caret->Low.x - field.Room.Low.x;
	};
	const auto scroll = [&] { return Ui().Layout().Find(Playing(name))->Field->Scroll.x; };
	for (int i = 0; i < 40; i++)
	{
		Write("m");
		Step();
		CHECK(caret() > -1);
		CHECK(caret() < 180.1f);
	}
	CHECK(scroll() > 300);
	Tap(InputControl::Home);
	Step();
	CHECK_EQ(scroll(), 0);
	Tap(InputControl::End);
	Step();
	for (int i = 0; i < 38; i++)
	{
		Tap(InputControl::Backspace);
		Step();
		CHECK(caret() < 180.1f);
	}
	CHECK_EQ(scroll(), 0); // Nothing is hidden while there is room.
	// Behind a space at the end as well.
	Write("mmmmmmmmmmmmm      ");
	Step();
	CHECK(caret() < 180.1f);
	CHECK(caret() > 170);
	Ui().Unfocus();
	Step();
	CHECK_EQ(scroll(), 0);

	// While the mouse is held beside the field it goes on.
	Point({150, 125});
	Send(InputControl::MouseLeft, 1);
	Point({500, 125});
	Step(5);
	const float first = scroll();
	Step(30);
	CHECK(scroll() > first);
}

TEST_CASE_FIXTURE(Written, "A click beside the text selects nothing, however long the button is held")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, std::string(100, 'i'));
	Begin();
	Point({298, 125}); // In the Padding, with more of the text beyond it.
	Send(InputControl::MouseLeft, 1);
	Step(10);
	Send(InputControl::MouseLeft, 0);
	Step();
	const FieldPlace& field = *Ui().Layout().Find(Playing(name))->Field;
	REQUIRE(field.Caret);
	CHECK(field.Selected.empty());
	CHECK(field.ShowsCaret);
}

TEST_CASE_FIXTURE(Written, "The caret is seen at the edge of a field without Padding")
{
	const Entity name = AddField("Name", Hud, {100, 100});
	Scene.TryGet<InputField>(name)->Padding = {0, 5};
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	Step();
	const FieldPlace& field = *Ui().Layout().Find(Playing(name))->Field;
	REQUIRE(field.Caret);
	CHECK(field.Caret->Low.x >= field.Seen.Low.x);
}

TEST_CASE_FIXTURE(Written, "Spaces at the end of a line look selected")
{
	const Entity note = AddField("Note", Hud, {100, 100}, {.IsMultiline = true}, "ab          \ncd");
	using enum InputControl;
	Begin();
	REQUIRE(Ui().Focus(Playing(note)));
	Tap(Left);
	Tap(Up);
	Tap(End);
	With(LeftShift, Right); // Only what ends the line.
	Step();
	const FieldPlace& field = *Ui().Layout().Find(Playing(note))->Field;
	REQUIRE_EQ(field.Selected.size(), 1u);
	const float begin = field.Selected.front().Low.x;
	CHECK(begin > field.Room.Low.x + 10 * 20 * 0.2f); // Behind the spaces.
	With(LeftControl, A);
	Step();
	const FieldPlace& all = *Ui().Layout().Find(Playing(note))->Field;
	REQUIRE_EQ(all.Selected.size(), 2u);
	CHECK(all.Selected.front().Size.x > begin - all.Room.Low.x);
}

TEST_CASE_FIXTURE(Written, "Several lines: Enter begins one, and the arrows go through them")
{
	const Entity note = AddField("Note", Hud, {100, 100}, {.IsMultiline = true});
	using enum InputControl;
	Begin();
	REQUIRE(Ui().Focus(Playing(note)));
	Write("ab");
	Tap(Enter);
	Write("cdef");
	Tap(KeypadEnter);
	Write("gh");
	CHECK_EQ(TextOf(note), "ab\ncdef\ngh");
	Tap(Up);
	Write("1");
	CHECK_EQ(TextOf(note).substr(0, 9).find('1') != std::string::npos, true); // In the second line.
	Tap(Backspace);
	Tap(End);
	Tap(Up); // Shorter than where it came from,
	Tap(Down);
	Write("2"); // but on the way back it is where it was.
	CHECK_EQ(TextOf(note), "ab\ncdef2\ngh");
	Tap(Up);
	Tap(Up);
	Write("0");
	CHECK_EQ(TextOf(note), "0ab\ncdef2\ngh");
	With(LeftControl, End);
	Tap(Home);
	Write("3");
	CHECK_EQ(TextOf(note), "0ab\ncdef2\n3gh");
	With(LeftShift, Up);
	CHECK_EQ(Ui().Layout().Find(Playing(note))->Field->Selected.size(), 2u);
	Tap(Down);

	// Long lines are broken, and what does not fit scrolls: the box is 90 units high inside, a line 24.
	With(LeftControl, End);
	Write(" and many more words that need many more lines than there is room for in here");
	Step();
	const FieldPlace& field = *Ui().Layout().Find(Playing(note))->Field;
	CHECK(field.Typed->Lines.size() > 5);
	CHECK(field.Scroll.y > 0);
	CHECK_EQ(field.Scroll.x, 0);
	CHECK(field.Caret->Low.y + field.Caret->Size.y < field.Room.Low.y + field.Room.Size.y + 1);
	const float low = field.Scroll.y;
	Point({150, 125});
	Step();
	Send(WheelY, 1);
	Step();
	CHECK(Ui().Layout().Find(Playing(note))->Field->Scroll.y < low);

	With(LeftControl, Enter);
	Step();
	REQUIRE_FALSE(Ui().News().empty());
	CHECK(Ui().News().back().IsSubmitted);
	CHECK_EQ(Focused(), "");
}

TEST_CASE_FIXTURE(Written, "In a menu one gets from field to field and on to a button with the keys")
{
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	const Entity name = AddField("Name", menu, {100, 50}, {.SelectedFirst = true}, "Ada");
	AddField("Note", menu, {100, 150}, {.IsMultiline = true});
	AddField("Off", menu, {100, 260}, {.IsEnabled = false});
	AddButton("Go", menu, {100, 350});
	using enum InputControl;
	Begin();
	CHECK_EQ(Focused(), ""); // Whoever uses the mouse has chosen nothing.
	Tap(Down);
	Step();
	CHECK_EQ(Focused(), "Name");
	CHECK_EQ(Seen(), "[Ada|");
	Tap(Down);
	CHECK_EQ(Focused(), "Note");
	Tap(Down); // Between its lines.
	CHECK_EQ(Focused(), "Note");
	Tap(Tab);
	CHECK_EQ(Focused(), "");
	CHECK_EQ(Game->Content().NameOf(Ui().Chosen()), "Go");
	With(LeftShift, Tab);
	CHECK_EQ(Focused(), "Note");
	With(LeftShift, Tab);
	CHECK_EQ(Focused(), "Name");
	Write("Bo");
	Tap(Enter);
	Step();
	CHECK_EQ(TextOf(name), "Bo");
	CHECK_EQ(Focused(), "");
	CHECK_EQ(Game->Content().NameOf(Ui().Chosen()), "Name"); // It is still there one is.
	Tap(Enter);
	Step();
	CHECK_EQ(Focused(), "Name");

	// With a gamepad one passes through it, and types only after pressing it.
	Tap(Escape);
	Tap(GamepadDown);
	CHECK_EQ(Game->Content().NameOf(Ui().Chosen()), "Note");
	CHECK_EQ(Focused(), "");
	Tap(GamepadSouth);
	CHECK_EQ(Focused(), "Note");
	Write("x");
	Tap(GamepadEast);
	CHECK_EQ(Focused(), "");
	Tap(GamepadSouth);
	Tap(GamepadDown);
	CHECK_EQ(Focused(), "");
	CHECK_EQ(Game->Content().NameOf(Ui().Chosen()), "Go");
	CHECK_FALSE(Ui().Focus(Playing(Scene.Find(Scene.IdOf(menu)))));
}

TEST_CASE_FIXTURE(Written, "Typing ends when the field is gone, hidden, turned off or behind a menu")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "Ada");
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsShown = false, .IsMenu = true});
	Begin();
	World& world = Game->Content();
	const auto begin = [&]
	{
		REQUIRE(Ui().Focus(Playing(name)));
		Write("B");
		Step();
		REQUIRE_EQ(Focused(), "Name");
	};
	begin();
	world.TryGet<InputField>(Playing(name))->IsEnabled = false;
	Step();
	CHECK_EQ(Focused(), "");
	CHECK_EQ(TextOf(name), "B");
	CHECK_FALSE(Ui().Focus(Playing(name)));
	world.TryGet<InputField>(Playing(name))->IsEnabled = true;
	begin();
	world.TryGet<Box>(Playing(name))->IsShown = false;
	Step();
	CHECK_EQ(Focused(), "");
	world.TryGet<Box>(Playing(name))->IsShown = true;
	begin();
	world.TryGet<Canvas>(Playing(menu))->IsShown = true;
	Step();
	CHECK_EQ(Focused(), "");
	world.TryGet<Canvas>(Playing(menu))->IsShown = false;
	begin();
	world.Remove<Label>(Playing(name));
	Write("x");
	Tap(InputControl::Backspace);
	Step();
	CHECK_EQ(Focused(), "");
	world.Add(Playing(name), Label{});
	begin();
	world.Destroy(Playing(name));
	Write("x");
	Tap(InputControl::Left);
	Tap(InputControl::Enter);
	Step();
	CHECK_EQ(Focused(), "");
}

TEST_CASE_FIXTURE(Written, "Outside of a menu Tab goes through the fields of a Canvas")
{
	AddField("One", Hud, {100, 100});
	AddField("Two", Hud, {100, 200});
	AddField("Off", Hud, {100, 300}, {.IsEnabled = false});
	AddField("Other", AddCanvas("Other"), {500, 100});
	Begin();
	ClickAt({150, 125});
	std::string visited;
	for (int i = 0; i < 3; i++)
	{
		visited += Focused() + " ";
		Tap(InputControl::Tab);
	}
	CHECK_EQ(visited, "One Two One ");
}

TEST_CASE_FIXTURE(Written, "Scripts hear what is typed, and can write into the field meanwhile")
{
	const Entity chat = AddField("Chat", Hud, {100, 100});
	Scene.Add(Hud, Scripts{{{.Script = Write("Chat", R"(
		local Chat = {}
		function Chat:Create() Shared.Heard = "" end
		function Chat:OnTextChanged(field, text) Shared.Heard = Shared.Heard .. field.Name .. "=" .. text .. ";" end
		function Chat:OnSubmit(field, text)
			Shared.Heard = Shared.Heard .. "sent " .. text .. ";"
			field.Text.Text = ""
			field.InputField:Focus()
		end
		function Chat:Update()
			local field = self.Entity:Find("Chat").InputField
			if field:WasChanged() then Shared.Changed = (Shared.Changed or 0) + 1 end
			if field:WasSubmitted() then Shared.Submitted = (Shared.Submitted or 0) + 1 end
		end
		return Chat)")}}});
	Begin();
	CHECK_FALSE(Run("return World.Find('Chat').InputField:IsFocused()").AsBool());
	CHECK(Run("return World.Find('Chat').InputField:Focus()").AsBool());
	CHECK(Run("return World.Find('Chat').InputField:IsFocused()").AsBool());
	CHECK_EQ(Run("return Interface.Chosen().Name").AsString(), "Chat");
	Write("Hi");
	Step();
	Write("!");
	Tap(InputControl::Enter);
	Step();
	CHECK_EQ(Run("return Shared.Heard").AsString(), "Chat=Hi;Chat=Hi!;sent Hi!;");
	CHECK_EQ(TextOf(chat), "");
	CHECK_EQ(Focused(), "Chat"); // For the next message.
	Write("Bye");
	Step();
	CHECK_EQ(TextOf(chat), "Bye");
	CHECK_EQ(Run("return Shared.Changed").AsReal(), 3);
	CHECK_EQ(Run("return Shared.Submitted").AsReal(), 1);

	Run("World.Find('Chat').Text.Text = 'B'");
	Step();
	Write("\u00e9");
	Step();
	CHECK_EQ(TextOf(chat), "B\u00e9");
	Run("World.Find('Chat').InputField:Unfocus()");
	CHECK_EQ(Focused(), "");
	CHECK_CONTAINS(Refuse("return World.Find('Hud').InputField:Focus()"), "InputField");
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Written, "A script can make emojis of what is typed, and the caret stays behind them")
{
	const Entity chat = AddField("Chat", Hud, {100, 100});
	Scene.Add(Hud, Scripts{{{.Script = Write("Chat", R"lua(
		local Chat = {}
		function Chat:OnTextChanged(field, text)
			field.Text.Text = text:gsub(":%)", "\u{1F642}"):gsub(":two:", "\u{1F468}\u{200D}\u{1F469}")
		end
		return Chat)lua")}}});
	Begin();
	REQUIRE(Ui().Focus(Playing(chat)));
	const std::string smile = "\U0001F642", two = "\U0001F468\u200D\U0001F469";
	Write("Hi :)");
	Step();
	CHECK_EQ(Seen(), "Hi " + smile + "|"); // At once, not only a step later.
	Write("!");
	Step();
	CHECK_EQ(Seen(), "Hi " + smile + "!|");
	Tap(InputControl::Home);
	Write(":two:");
	Step();
	CHECK_EQ(Seen(), two + "|Hi " + smile + "!");
	Tap(InputControl::Backspace);
	Step();
	CHECK_EQ(Seen(), "|Hi " + smile + "!");
	ExpectNoProblems();
}

TEST_CASE_FIXTURE(Written, "What the commands and recordings do: click it, and type")
{
	const Entity code = AddField("Code", Hud, {100, 100}, {.ContentType = InputContent::Integer, .MaxLength = 4}),
				 fixed = AddField("Fixed", Hud, {100, 200}, {.IsReadOnly = true}, "no");
	const Entity bare = AddField("Bare", Hud, {100, 300});
	Scene.Remove<Label>(bare);
	Begin();
	CHECK_CONTAINS(Ui().Type("1").GetError().Message, "no InputField has the focus");
	REQUIRE(Ui().Click(Playing(code)));
	CHECK(Ui().Type("12345"));
	CHECK_EQ(TextOf(code), "1234");
	CHECK_CONTAINS(Ui().Type("5").GetError().Message,
		"'Code' accepts nothing of this text: its ContentType is Integer, "
		"and it holds 4 characters at most");
	REQUIRE(Ui().Click(Playing(fixed)));
	CHECK_CONTAINS(Ui().Type("x").GetError().Message, "'Fixed' is read-only");
	CHECK_CONTAINS(Ui().Click(Playing(bare)).GetError().Message, "no Text");
	CHECK_CONTAINS(Ui().Click(Playing(Hud)).GetError().Message, "neither a Button nor an InputField");
	Step();
	CHECK(Ui().Clicks().empty());
}

TEST_CASE_FIXTURE(Written, "Text that is centred or at the right keeps its place, and a small field its middle")
{
	const Entity name = AddField("Name", Hud, {100, 100});
	Scene.TryGet<Label>(name)->Align = TextAlign::Middle;
	Scene.TryGet<Box>(name)->Size.y = 12; // Lower than a line of its text.
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	const auto caret = [&]
	{
		const FieldPlace::Part& part = *Ui().Layout().Find(Playing(name))->Field->Caret;
		return part.Low + part.Size / 2.0f;
	};
	CHECK(caret().x == doctest::Approx(100));
	CHECK(caret().y == doctest::Approx(6));
	Write("mm");
	const float wide = caret().x;
	CHECK(wide > 110);
	Game->Content().TryGet<Label>(Playing(name))->Align = TextAlign::Right;
	Step();
	CHECK(caret().x == doctest::Approx(190).epsilon(0.01));
	CHECK(caret().x <= 190);
	Tap(InputControl::Home);
	CHECK(caret().x == doctest::Approx(190 - 2 * (wide - 100)).epsilon(0.01));
}

TEST_CASE_FIXTURE(Written, "A sign that arrives in parts, as from a keyboard, is put together")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "x\U0001F1E9\U0001F1EA");
	const std::string family = "\U0001F468\u200D\U0001F469\u200D\U0001F467", flag = "\U0001F1EB\U0001F1F7";
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	Tap(InputControl::Home);
	const auto write = [&](const std::string& text)
	{
		for (size_t at = 0; at < text.size();)
		{
			Game->Push({.Character = NextCharacter(text, at)});
			Step();
		}
	};
	write(family);
	Tap(InputControl::Right);
	write(flag);
	CHECK_EQ(TextOf(name), family + "x" + flag + "\U0001F1E9\U0001F1EA");
}

TEST_CASE_FIXTURE(Written, "Two clicks select the word under the mouse, also at the end of it")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "one two");
	const Entity note = AddField("Note", Hud, {100, 200}, {.IsMultiline = true}, "mmmmmmmmm-mmmmmmmmm");
	Begin();
	const auto twice = [&](Entity field, size_t byte, float aside)
	{
		const BoxPlace box = *Ui().Layout().Find(Playing(field));
		const std::shared_ptr<const TextLines> lines =
			Assets.Kept<TextBook>().Get(*box.Writing, box.Writing->Text, 180, true);
		const TextStop& stop = lines->StopFor(byte, aside > 0);
		const vec2 at = box.Place(box.BeginOf(*lines, lines->Lines[stop.Line]) + vec2(stop.X + aside, -5));
		ClickAt(at);
		ClickAt(at);
		const std::string seen = Seen();
		Step(60);
		return seen;
	};
	CHECK_EQ(twice(name, 3, -2), "[one| two");
	CHECK_EQ(twice(name, 0, 1), "[one| two");
	CHECK_EQ(twice(name, 7, 20), "one [two|");
	CHECK_EQ(twice(note, 9, -2), "[mmmmmmmmm|-mmmmmmmmm");
	twice(note, 10,
		10); // Behind the end of the first line: its last sign, and not the word that begins the next one.
	Write("+");
	CHECK_EQ(TextOf(note), "mmmmmmmmm+mmmmmmmmm");
}

TEST_CASE_FIXTURE(Written, "The end of a line that is broken without a space is behind its last sign")
{
	const Entity note = AddField("Note", Hud, {100, 100}, {.IsMultiline = true}, "mmmmmmmmm-mmmmmmmmm");
	Scene.TryGet<Label>(note)->Place = TextPlace::Top;
	using enum InputControl;
	Begin();
	REQUIRE(Ui().Focus(Playing(note)));
	const auto line = [&]
	{
		const FieldPlace& field = *Ui().Layout().Find(Playing(note))->Field;
		return std::round((field.Caret->Low.y - field.Room.Low.y) / (field.Typed->Size.y / 2));
	};
	With(LeftControl, Home);
	Tap(End);
	CHECK_EQ(line(), 0);
	Step();
	CHECK_EQ(line(), 0);
	Tap(End); // It is there already.
	CHECK_EQ(line(), 0);
	Tap(Down); // And comes back to the same place.
	CHECK_EQ(line(), 1);
	Tap(Up);
	CHECK_EQ(line(), 0);
	With(LeftShift, Home);
	CHECK_EQ(Ui().Layout().Find(Playing(note))->Field->Selected.size(), 1u);
	Tap(End);
	Write("+");
	CHECK_EQ(TextOf(note), "mmmmmmmmm-+mmmmmmmmm");
	Tap(Backspace);
	With(LeftControl, Home);
	Tap(End);
	Tap(Left);
	Tap(Right); // The same place in the text, but now it is where the next letter is.
	CHECK_EQ(line(), 1);
	Tap(Home);
	CHECK_EQ(line(), 1);
	ClickAt({289, 112}); // Behind the first line.
	CHECK_EQ(line(), 0);
}

TEST_CASE_FIXTURE(Written, "The arrows go through the lines of a password as well")
{
	const Entity secret = AddField(
		"Secret", Hud, {100, 100}, {.ContentType = InputContent::Password, .IsMultiline = true}, std::string(40, 'x'));
	using enum InputControl;
	Begin();
	REQUIRE(Ui().Focus(Playing(secret)));
	const std::vector<TextStop>& stops = Ui().Layout().Find(Playing(secret))->Field->Typed->Stops;
	const size_t perLine = size_t(std::ranges::count(stops, 0u, &TextStop::Line)) - 1;
	REQUIRE(perLine < 40);
	With(LeftControl, Home);
	Tap(Down);
	Write("1");
	CHECK_EQ(TextOf(secret).find('1'), perLine);
	Tap(Backspace);
	Tap(Up);
	Write("2");
	CHECK_EQ(TextOf(secret).find('2'), 0u);
}

TEST_CASE_FIXTURE(Written, "A field that is lower than a line, or as wide as its text, stands still while one types")
{
	const Entity flat = AddField("Flat", Hud, {100, 100}, {.IsMultiline = true}, "1\n2\n");
	Scene.TryGet<Box>(flat)->Size.y = 24;
	const Entity tight = AddField("Tight", Hud, {100, 200});
	Scene.TryGet<Box>(tight)->SizeToContent = BoxFit::Width;
	Begin();
	const auto scroll = [&] { return Ui().Layout().Find(Ui().Focused())->Field->Scroll; };
	REQUIRE(Ui().Focus(Playing(flat)));
	Tap(InputControl::End);
	Write("a");
	Step();
	const float before = scroll().y;
	CHECK(before > 30);
	for (const char* letter : {"b", "c"})
	{
		Write(letter);
		Step();
		CHECK_EQ(scroll().y, before);
	}
	REQUIRE(Ui().Focus(Playing(tight)));
	for (const char* letter : {"a", " ", " ", "b"})
	{
		Write(letter);
		Step();
		CHECK_EQ(scroll().x, 0);
		const BoxPlace& box = *Ui().Layout().Find(Playing(tight));
		CHECK(box.Field->Caret->Low.x + box.Field->Caret->Size.x <= box.Size.x - 9.99f);
	}
}

TEST_CASE_FIXTURE(Written, "What is seen of a field")
{
	const Entity one = AddField("One", Hud, {100, 100}, {.Placeholder = "Name\n(optional)"}),
				 more = AddField("More", Hud, {100, 200}, {.Placeholder = "Name\n(optional)", .IsMultiline = true}),
				 narrow = AddField("Narrow", Hud, {100, 350}, {}, "Ada"),
				 tight = AddField("Tight", Hud, {400, 100}, {.IsMultiline = true}, "\u00C9g");
	Scene.TryGet<Label>(tight)->LineHeight = 1; // Less than the letters are high.
	Scene.TryGet<Label>(more)->Outline = 3;
	Scene.TryGet<Label>(more)->ShadowOffset = {4, -4};
	Scene.TryGet<Box>(narrow)->Size.x = 9; // Its Padding is 10 on each side.
	Begin();
	const auto placeOf = [&](Entity field) -> const BoxPlace& { return *Ui().Layout().Find(Playing(field)); };
	CHECK_EQ(placeOf(one).Text->Lines.size(), 1u);
	CHECK_EQ(placeOf(more).Text->Lines.size(), 2u);
	CHECK_EQ(placeOf(one).Field->Seen.Low, vec2(8, 0)); // A tenth of the letters' size beside the Padding.
	CHECK_EQ(placeOf(one).Field->Seen.Size, vec2(184, 50));
	CHECK_EQ(placeOf(more).Field->Seen.Low, vec2(3, 0)); // The outline and the shadow, as far as there is Padding.
	CHECK_EQ(placeOf(more).Field->Seen.Size, vec2(194, 100));
	CHECK_EQ(placeOf(narrow).Field->Seen.Size.x, 1); // Nothing beside the Box.
	CHECK_EQ(placeOf(narrow).Field->Seen.Low.x, 8);
	const Font& font = *placeOf(tight).Text->Fonts.front();
	const float over = (font.Ascent() + font.Descent() - 1) * 20 / 2;
	REQUIRE(over > 1);
	CHECK(placeOf(tight).Field->Seen.Low.y == doctest::Approx(5 - over));
	CHECK(placeOf(tight).Field->Seen.Size.y == doctest::Approx(90 + 2 * over));
}

TEST_CASE_FIXTURE(Written, "In a menu a key that is no arrow leaves the field alone")
{
	const Entity menu = AddCanvas("Menu", {.Size = {1000, 500}, .IsMenu = true});
	const Entity name = AddField("Name", menu, {100, 50}, {}, "Ada"),
				 secret = AddField("Password", menu, {100, 150}, {}, "x");
	using enum InputControl;
	Begin();
	for (const InputControl key : {LeftShift, B})
	{
		Tap(key);
		Write("b");
		Step(2);
		CHECK_EQ(Focused(), "");
		CHECK_EQ(TextOf(name), "Ada");
	}
	REQUIRE(Ui().Focus(Playing(secret)));
	Tap(Enter);
	Game->Content().TryGet<InputField>(Playing(secret))->IsEnabled = false; // As a script does while it waits.
	Step(2);
	CHECK_EQ(Focused(), "");
	Tap(Enter); // On the one that is chosen now.
	CHECK_EQ(Focused(), "Name");
}

TEST_CASE_FIXTURE(Written, "A Pause Menu that begins with a field closes with the second Esc as well")
{
	const Entity pause = AddCanvas(
		"Pause", {.Size = {1000, 500}, .Purpose = CanvasPurpose::PauseMenu, .IsShown = false, .IsMenu = true});
	AddField("Name", pause, {100, 50});
	Begin();
	for (const bool isOpen : {true, false})
	{
		Tap(InputControl::Escape);
		Step(2);
		CHECK_EQ(Ui().IsPaused(), isOpen);
	}
}

TEST_CASE_FIXTURE(Written, "A pointer that nobody sees clicks nothing, and typing brings it back")
{
	Settings.Input.Actions.push_back({.Name = "Turn", .Bindings = {{InputControl::MouseX}}});
	const Entity chat = AddField("Chat", Hud, {100, 100});
	Begin();
	CHECK(Game->HoldsPointer());
	Ui().HidePointer(true);
	ClickAt({150, 125});
	Send(InputControl::MouseX, 5);
	Step();
	CHECK_EQ(Focused(), "");
	CHECK_EQ(Ui().Chosen(), Entity::None);
	CHECK(Did("Shoot"));
	CHECK_NE(Game->Input().Find("Turn")->Value.x, 0);

	REQUIRE(Ui().Focus(Playing(chat)));
	CHECK_FALSE(Game->HoldsPointer());
	Ui().HidePointer(false);
	Send(InputControl::MouseX, 5);
	Step();
	CHECK_EQ(Game->Input().Find("Turn")->Value.x, 0); // It points at something now.
	ClickAt({600, 300});
	Step();
	CHECK(Game->HoldsPointer());
}

TEST_CASE_FIXTURE(Written, "The pointer stays until a button that ends the typing is let go of")
{
	Settings.Input.Actions.push_back({.Name = "Turn", .Bindings = {{InputControl::MouseX}}});
	const Entity chat = AddField("Chat", Hud, {100, 100}), send = AddButton("Send", Hud, {320, 100});
	Begin();
	REQUIRE(Ui().Focus(Playing(chat)));
	Step();
	Point({350, 125});
	Send(InputControl::MouseLeft, 1);
	CHECK_EQ(Focused(), "");
	CHECK_FALSE(Game->HoldsPointer());
	Ui().HidePointer(Game->HoldsPointer()); // As the window does it.
	Step(5);
	Send(InputControl::MouseLeft, 0);
	Step();
	CHECK(Ui().WasClicked(Playing(send)));
	CHECK(Game->HoldsPointer());
}

TEST_CASE_FIXTURE(Written, "Esc does not bring back what a script has removed")
{
	const Entity chat = AddField("Chat", Hud, {100, 100}, {}, "Hi!");
	Begin();
	const auto clear = [&](std::string text) { Game->Content().TryGet<Label>(Playing(chat))->Text = std::move(text); };
	REQUIRE(Ui().Focus(Playing(chat)));
	clear("");
	Tap(InputControl::Escape); // Before the next step, and
	Step();
	CHECK_EQ(TextOf(chat), "");
	CHECK(Ui().News().empty());
	REQUIRE(Ui().Focus(Playing(chat)));
	clear("Hi!");
	Step(); // after it.
	Tap(InputControl::Escape);
	Step();
	CHECK_EQ(TextOf(chat), "Hi!");
	CHECK(Ui().News().empty());

	// One that only corrects what is typed does not take the way back.
	REQUIRE(Ui().Focus(Playing(chat)));
	Write("bye");
	clear("BYE");
	Step();
	Tap(InputControl::Escape);
	Step();
	CHECK_EQ(TextOf(chat), "Hi!");
}

TEST_CASE_FIXTURE(Written, "Only the last key that was pressed goes on")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, std::string(40, 'x'));
	Begin();
	REQUIRE(Ui().Focus(Playing(name)));
	Tap(InputControl::End);
	Send(InputControl::Backspace, 1);
	Step(30);
	Send(InputControl::A, 1);
	Write("a");
	Step(10);
	CHECK_EQ(TextOf(name).back(), 'a');
	Send(InputControl::Backspace, 0);
}

TEST_CASE_FIXTURE(Written, "The wheel moves the text that it is over, and no other")
{
	const Entity note = AddField("Note", Hud, {100, 100}, {.IsMultiline = true}, "1\n2\n3\n4\n5\n6\n7\n8");
	Settings.Input.Actions.push_back({.Name = "Zoom", .Bindings = {{InputControl::WheelY}}});
	Begin();
	Point({600, 300});
	REQUIRE(Ui().Focus(Playing(note)));
	Step();
	const auto scroll = [&] { return Ui().Layout().Find(Playing(note))->Field->Scroll.y; };
	const float before = scroll();
	REQUIRE(before > 50);
	Send(InputControl::WheelY, 1);
	Step();
	CHECK_EQ(scroll(), before);
	CHECK_NE(Game->Input().Find("Zoom")->Value.x, 0);
	Point({150, 125});
	Send(InputControl::WheelY, 1);
	Step();
	CHECK(scroll() < before);
	CHECK_EQ(Game->Input().Find("Zoom")->Value.x, 0);
}

TEST_CASE_FIXTURE(Written, "A recording clicks a field and types into it, also in one go")
{
	const Entity name = AddField("Name", Hud, {100, 100}, {}, "Ada"), other = AddField("Other", Hud, {100, 200});
	Begin();
	Recording recording;
	recording.Steps = 3;
	recording.Input = {{.Step = 1, .Click = Scene.IdOf(other), .Text = "Bo"},
		{.Step = 2, .Click = Scene.IdOf(name), .Text = "Eve"}, {.Step = 3, .Text = "lyn"}};
	const Result<void> good = Replay(*Game, recording, [](uint64_t) { return Result<void>(); });
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	CHECK_EQ(TextOf(name), "Evelyn");
	CHECK_EQ(TextOf(other), "Bo");

	REQUIRE(Ui().Click(Playing(name)));
	Tap(InputControl::Escape);
	REQUIRE(Ui().Click(Playing(name)));
	CHECK(Ui().Type("")); // In place of what is selected.
	CHECK_EQ(TextOf(name), "");
	Game->Content().Destroy(Playing(name));
	CHECK_EQ(Ui().Focused(), Entity::None);
}

TEST_SUITE_END();
