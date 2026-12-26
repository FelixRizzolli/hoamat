#include "HoamatPeopleAppearance.h"
#include "HoamatPeopleMath.h"

namespace
{
	struct FGarment
	{
		const TCHAR* Slot;
		const TCHAR* Item;
		FLinearColor Colour;
	};

	const FLinearColor Blue(0.022f, 0.055f, 0.19f), Navy(0.012f, 0.02f, 0.06f), Denim(0.022f, 0.052f, 0.115f), Black(0.012f, 0.012f, 0.014f);
	const FLinearColor White(0.72f, 0.72f, 0.7f), Grey(0.12f, 0.12f, 0.125f), Brown(0.105f, 0.052f, 0.024f), Beige(0.36f, 0.27f, 0.17f);
	const FLinearColor Green(0.028f, 0.07f, 0.045f), Red(0.2f, 0.02f, 0.02f), Orange(0.75f, 0.16f, 0.01f), Yellow(0.62f, 0.42f, 0.04f), Teal(0.03f, 0.2f, 0.22f);

	const FLinearColor Everyday[] = { Blue, Navy, Grey, White, Beige, Green, Red, Teal, Yellow, Brown };

	/** Clothes for the outfit words of the people data. The creator has no uniforms yet, so those are the nearest plain clothes. */
	TArray<FGarment> Clothes(FName Outfit, bool bWoman, uint32 Key)
	{
		const FLinearColor Mine = Everyday[Key % UE_ARRAY_COUNT(Everyday)];
		const FLinearColor Dark = (Key >> 8) % 2 ? Navy : Grey;
		const FString Word = Outfit.ToString();
		if (Word == TEXT("work_farm")) { return { { TEXT("legs"), TEXT("jeans"), Denim }, { TEXT("shirt"), TEXT("checked"), Mine }, { TEXT("apron"), TEXT("blue"), Blue }, { TEXT("shoes"), TEXT("boots"), Brown } }; }
		if (Word == TEXT("work_cellar")) { return { { TEXT("legs"), TEXT("jeans"), Denim }, { TEXT("shirt"), TEXT("shirt"), Grey }, { TEXT("apron"), TEXT("blue"), Blue }, { TEXT("shoes"), TEXT("boots"), Black } }; }
		if (Word == TEXT("work_forest")) { return { { TEXT("legs"), TEXT("jeans"), Green }, { TEXT("shirt"), TEXT("checked"), Red }, { TEXT("belt"), TEXT("braces"), Red }, { TEXT("shoes"), TEXT("boots"), Brown } }; }
		if (Word == TEXT("work_vis")) { return { { TEXT("legs"), TEXT("jeans"), Orange }, { TEXT("jacket"), TEXT("work"), Orange }, { TEXT("shoes"), TEXT("boots"), Black } }; }
		if (Word == TEXT("work_plain")) { return { { TEXT("legs"), TEXT("jeans"), Dark }, { TEXT("jacket"), TEXT("work"), Dark }, { TEXT("shoes"), TEXT("boots"), Black } }; }
		if (Word == TEXT("beekeeper")) { return { { TEXT("legs"), TEXT("chino"), White }, { TEXT("jacket"), TEXT("work"), White }, { TEXT("hat"), TEXT("felt"), Beige }, { TEXT("shoes"), TEXT("boots"), Brown } }; }
		if (Word == TEXT("medical")) { return { { TEXT("legs"), TEXT("chino"), White }, { TEXT("shoes"), TEXT("trainers"), White }, { TEXT("top"), TEXT("tshirt"), White } }; }
		if (Word == TEXT("kitchen")) { return { { TEXT("legs"), TEXT("chino"), Black }, { TEXT("shirt"), TEXT("shirt"), White }, { TEXT("apron"), TEXT("blue"), White }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("waiter")) { return { { TEXT("legs"), TEXT("chino"), Black }, { TEXT("shirt"), TEXT("shirt"), White }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("shop")) { return { { TEXT("legs"), TEXT("chino"), Dark }, { TEXT("shirt"), TEXT("shirt"), Mine }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("office")) { return { { TEXT("legs"), TEXT("chino"), Dark }, { TEXT("shirt"), TEXT("shirt"), (Key >> 4) % 2 ? White : Mine }, { TEXT("shoes"), TEXT("trainers"), Brown } }; }
		if (Word == TEXT("police")) { return { { TEXT("legs"), TEXT("chino"), Navy }, { TEXT("shirt"), TEXT("shirt"), Blue }, { TEXT("hat"), TEXT("cap"), Navy }, { TEXT("shoes"), TEXT("boots"), Black } }; }
		if (Word == TEXT("uniform_bus")) { return { { TEXT("legs"), TEXT("chino"), Navy }, { TEXT("shirt"), TEXT("shirt"), White }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("post")) { return { { TEXT("legs"), TEXT("chino"), Navy }, { TEXT("jacket"), TEXT("fleece"), Yellow }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("priest") || Word == TEXT("suit")) { return { { TEXT("legs"), TEXT("chino"), Black }, { TEXT("shirt"), TEXT("shirt"), Word == TEXT("suit") ? White : Black }, { TEXT("jacket"), TEXT("knit"), Black }, { TEXT("shoes"), TEXT("trainers"), Black } }; }
		if (Word == TEXT("tourist")) { return { { TEXT("legs"), TEXT("shorts"), Beige }, { TEXT("top"), TEXT("tshirt"), Mine }, { TEXT("hat"), TEXT("cap"), Red }, { TEXT("shoes"), TEXT("trainers"), Grey } }; }
		if (Word == TEXT("casual_old")) { return { bWoman ? FGarment{ TEXT("legs"), TEXT("skirt"), Dark } : FGarment{ TEXT("legs"), TEXT("chino"), Brown },
			{ TEXT("shirt"), TEXT("shirt"), White }, { TEXT("jacket"), TEXT("knit"), Mine }, { TEXT("shoes"), TEXT("trainers"), Brown } }; }
		if (Word == TEXT("teen")) { return { { TEXT("legs"), TEXT("jeans"), Black }, { TEXT("jacket"), TEXT("hoodie"), Mine }, { TEXT("shoes"), TEXT("trainers"), White } }; }
		return { { TEXT("legs"), TEXT("jeans"), Denim }, { TEXT("top"), TEXT("tshirt"), Mine }, { TEXT("shoes"), TEXT("trainers"), Grey } };
	}

	/** Words like grey_short, dark_plait or brown_beard, free text of the writers */
	void Hair(FPeopleAppearance& Look, const FPeoplePerson& Person, int32 Age, TFunctionRef<float(uint32)> Roll)
	{
		const FString Words = Person.Look.Hair.ToString();
		const auto Has = [&Words](const TCHAR* Word) { return Words.Contains(Word); };
		const bool bWoman = Look.Base == TEXT("Woman");

		float Melanin = 0.35f + 0.55f * Roll(20);
		float Redness = 0.1f + 0.2f * Roll(21);
		// from about 40 on, everybody at an own pace
		float Greyness = FMath::Clamp((Age - 38 - 14 * Roll(22)) / 28.f, 0.f, 1.f);
		if (Has(TEXT("blond"))) { Melanin = 0.18f; }
		else if (Has(TEXT("brown"))) { Melanin = 0.55f; }
		else if (Has(TEXT("dark"))) { Melanin = 0.85f; }
		else if (Has(TEXT("auburn"))) { Melanin = 0.5f; Redness = 0.7f; }
		if (Has(TEXT("white"))) { Greyness = 1; }
		else if (Has(TEXT("silver"))) { Greyness = 0.9f; }
		else if (Has(TEXT("grey"))) { Greyness = FMath::Max(Greyness, 0.65f); }
		else if (!Person.Look.Hair.IsNone()) { Greyness = FMath::Min(Greyness, 0.25f); }

		const TCHAR* Style = nullptr;
		if (Has(TEXT("ring"))) { Style = TEXT("s_hair_loss"); }
		else if (Has(TEXT("thin"))) { Style = TEXT("s_recede_messy"); }
		else if (Has(TEXT("bun")) || Has(TEXT("_set"))) { Style = TEXT("s_updo"); }
		else if (Has(TEXT("plait"))) { Style = TEXT("s_updo_braids"); }
		else if (Has(TEXT("ponytail"))) { Style = TEXT("s_low_ponytail"); }
		else if (Has(TEXT("bob"))) { Style = TEXT("m_bob_straight"); }
		else if (Has(TEXT("curly"))) { Style = bWoman ? TEXT("m_bob_curly") : TEXT("s_coil"); }
		else if (Has(TEXT("gelled")) || Has(TEXT("combed"))) { Style = TEXT("s_slick_back"); }
		else if (Has(TEXT("long")) || Has(TEXT("straight"))) { Style = TEXT("l_straight"); }
		else if (Has(TEXT("wavy")) || Has(TEXT("messy"))) { Style = TEXT("m_layered"); }
		else if (Has(TEXT("short"))) { Style = bWoman ? TEXT("s_pixie") : TEXT("s_side_swept_fringe"); }
		if (!Style)
		{
			const TCHAR* Women[] = { TEXT("m_layered"), TEXT("m_bob_straight"), TEXT("s_low_ponytail"), TEXT("l_straight"), TEXT("m_bob_bangs"), TEXT("s_updo"), TEXT("s_pixie") };
			const TCHAR* Older[] = { TEXT("s_pixie"), TEXT("s_updo"), TEXT("m_bob_curly"), TEXT("m_bob_straight") };
			const TCHAR* Men[] = { TEXT("s_side_swept_fringe"), TEXT("s_slick_back"), TEXT("s_buzz_cut"), TEXT("s_clean"), TEXT("m_layered") };
			const TCHAR* Losing[] = { TEXT("s_hair_loss"), TEXT("s_recede_messy"), TEXT("s_balding_stubble"), TEXT("s_side_swept_fringe") };
			const float At = Roll(23);
			Style = bWoman ? (Age > 62 ? Older[int32(At * 4)] : Women[int32(At * 7)]) : Age > 48 ? Losing[int32(At * 4)] : Men[int32(At * 5)];
		}
		Look.Choices.Add(TEXT("hair_style"), Style);
		Look.Sliders.Add(TEXT("hair_melanin"), Melanin);
		Look.Sliders.Add(TEXT("hair_redness"), Redness);
		Look.Sliders.Add(TEXT("hair_grey"), Greyness);
		if (bWoman)
		{
			return;
		}
		if (Has(TEXT("beard"))) { Look.Choices.Add(TEXT("hair_beard"), Age > 60 ? TEXT("l_full") : TEXT("s_full")); Look.Choices.Add(TEXT("hair_moustache"), TEXT("s_full")); }
		else if (Has(TEXT("moustache"))) { Look.Choices.Add(TEXT("hair_moustache"), TEXT("s_full")); }
		else if (Has(TEXT("stubble"))) { Look.Choices.Add(TEXT("hair_stubble"), TEXT("short")); }
		else if (Age > 24 && Person.Look.Hair.IsNone())
		{
			const float At = Roll(24);
			if (At < 0.18f) { Look.Choices.Add(TEXT("hair_beard"), TEXT("s_full")); Look.Choices.Add(TEXT("hair_moustache"), TEXT("s_full")); }
			else if (At < 0.26f) { Look.Choices.Add(TEXT("hair_moustache"), TEXT("s_full")); }
			else if (At < 0.5f) { Look.Choices.Add(TEXT("hair_stubble"), TEXT("short")); }
		}
	}
}

FPeopleAppearance FPeopleAppearance::Of(const FPeoplePerson& Person, const FDateTime& Date, const FPeopleWeather& Weather)
{
	FPeopleAppearance Look;
	const int32 Age = Person.AgeOn(Date);
	if (Age < YoungestBody)
	{
		return Look;
	}
	const uint32 Key = PeopleMath::Key(Person.Id);
	const auto Roll = [Key](uint32 What) { return PeopleMath::Roll(Key, What); };
	const auto Around = [&Roll](uint32 What, float Reach) { return (Roll(What) * 2 - 1) * Reach; };
	const bool bWoman = Person.Gender == TEXT('f') || (Person.Gender != TEXT('m') && Key % 2);
	Look.bHasBody = true;
	Look.Base = bWoman ? TEXT("Woman") : TEXT("Man");

	// the ends of the height slider, from character.json and shape.json of the bake
	const float Middle = bWoman ? 168 : 176, Down = bWoman ? 13 : 15, Up = bWoman ? 15 : 17;
	const float Off = Person.Look.Height * 100 - Middle;
	Look.Sliders.Add(TEXT("body_height"), FMath::Clamp(Off / (Off < 0 ? Down : Up), -1.f, 1.f));
	const FString Build = Person.Look.Build.ToString();
	Look.Sliders.Add(TEXT("body_weight"), Around(1, 0.12f) + (Build == TEXT("slim") ? -0.55f : Build == TEXT("stout") ? 0.6f : Build == TEXT("athletic") ? -0.15f : 0.05f));
	Look.Sliders.Add(TEXT("body_muscles"), Around(2, 0.12f) + (Build == TEXT("athletic") ? 0.5f : Age > 70 ? -0.35f : 0.f));
	Look.Sliders.Add(TEXT("body_posture"), Around(3, 0.2f) - FMath::Clamp((Age - 60) / 35.f, 0.f, 0.8f));

	const auto Preset = [&Roll](uint32 What) { return FName(*FString::Printf(TEXT("p%d"), 1 + int32(Roll(What) * 10))); };
	Look.Choices.Add(TEXT("face_shape"), Preset(4));
	Look.Choices.Add(TEXT("face_shape_b"), Preset(5));
	Look.Sliders.Add(TEXT("face_mix"), Roll(6));
	const TCHAR* Features[] = { TEXT("face_length"), TEXT("face_width"), TEXT("face_eye_size"), TEXT("face_eye_spacing"), TEXT("face_nose_size"), TEXT("face_nose_width"),
		TEXT("face_nose_hump"), TEXT("face_cheeks"), TEXT("face_mouth_width"), TEXT("face_jaw_width"), TEXT("face_chin_width"), TEXT("face_ear_size"), TEXT("face_asymmetry") };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Features); ++i)
	{
		Look.Sliders.Add(Features[i], Around(40 + i, 0.4f));
	}

	Look.Choices.Add(TEXT("skin_face"), FName(*FString::Printf(TEXT("face%d"), 1 + int32(Roll(7) * 8))));
	Look.Sliders.Add(TEXT("skin_age"), FMath::Clamp((Age - 28) / 50.f, 0.f, 1.f));
	Look.Sliders.Add(TEXT("skin_tone"), 0.08f + 0.27f * Roll(8));
	Look.Sliders.Add(TEXT("skin_freckles"), FMath::Max(0.f, Roll(9) - 0.75f) * 2);
	Look.Sliders.Add(TEXT("skin_redness"), 0.3f * Roll(10));
	const TCHAR* Eyes[] = { TEXT("brown"), TEXT("dark_brown"), TEXT("hazel"), TEXT("green"), TEXT("grey"), TEXT("blue"), TEXT("light_blue"), TEXT("brown") };
	const FName Eye(Eyes[int32(Roll(11) * 8)]);
	Look.Choices.Add(TEXT("skin_eye_left"), Eye);
	Look.Choices.Add(TEXT("skin_eye_right"), Eye);

	Hair(Look, Person, Age, Roll);

	// every slot is named, or the default clothes of the creator would show
	for (const TCHAR* Slot : { TEXT("legs"), TEXT("top"), TEXT("shirt"), TEXT("jacket"), TEXT("belt"), TEXT("apron"), TEXT("hat") })
	{
		Look.Choices.Add(FName(*FString::Printf(TEXT("clothes_%s"), Slot)), TEXT("none"));
	}
	const auto Wear = [&Look](const TCHAR* Slot, const TCHAR* Item, const FLinearColor& Colour)
	{
		Look.Choices.Add(FName(*FString::Printf(TEXT("clothes_%s"), Slot)), Item);
		Look.Colours.Add(FName(*FString::Printf(TEXT("clothes_%s_colour"), Slot)), Colour);
	};
	for (const FGarment& Garment : Clothes(Person.Look.Outfit, bWoman, Key))
	{
		Wear(Garment.Slot, Garment.Item, Garment.Colour);
	}
	if (Look.Choices[TEXT("clothes_top")] == TEXT("none") && Look.Choices[TEXT("clothes_shirt")] == TEXT("none"))
	{
		Wear(TEXT("top"), TEXT("tshirt"), White);
	}
	if (Weather.Temperature < 12 && Look.Choices[TEXT("clothes_jacket")] == TEXT("none"))
	{
		Wear(TEXT("jacket"), (Key >> 12) % 2 ? TEXT("fleece") : TEXT("knit"), Everyday[(Key >> 16) % UE_ARRAY_COUNT(Everyday)]);
	}
	if (Weather.Temperature < 12 && Look.Choices[TEXT("clothes_legs")] == TEXT("shorts"))
	{
		Wear(TEXT("legs"), TEXT("jeans"), Denim);
	}
	if (Weather.Temperature < 3 && Look.Choices[TEXT("clothes_hat")] == TEXT("none") && Roll(12) < 0.6f)
	{
		Wear(TEXT("hat"), TEXT("beanie"), Everyday[(Key >> 20) % UE_ARRAY_COUNT(Everyday)]);
	}
	return Look;
}
