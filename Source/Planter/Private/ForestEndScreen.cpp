#include "ForestEndScreen.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "ForestLink.h"

namespace
{
	const FLinearColor Pale = FLinearColor::FromSRGBColor(FColor(232, 226, 208));
	const FLinearColor Dim = FLinearColor::FromSRGBColor(FColor(150, 158, 150));

	/** Numbers the way JavaScript prints them: 3 instead of 3.000, 0.25 instead of 0.250000. */
	FString JsNumber(double Value)
	{
		if (FMath::IsNearlyEqual(Value, FMath::RoundToDouble(Value), 1e-9))
		{
			return FString::Printf(TEXT("%lld"), static_cast<int64>(FMath::RoundToDouble(Value)));
		}
		FString Text = FString::Printf(TEXT("%.3f"), Value);
		while (Text.EndsWith(TEXT("0")))
		{
			Text.LeftChopInline(1);
		}
		return Text;
	}

	const TCHAR* Because(const FString& Key)
	{
		if (Key == TEXT("push")) return TEXT("you pushed your way through the trees");
		if (Key == TEXT("rescue")) return TEXT("the kin's rescue worked");
		if (Key == TEXT("roam")) return TEXT("you ranged so wide the wall could hardly hold you");
		if (Key == TEXT("edge")) return TEXT("the two of you planted at the wall to push it out");
		if (Key == TEXT("grow")) return TEXT("the space was growing");
		if (Key == TEXT("sparse")) return TEXT("the forest was thin and you walked too freely");
		if (Key == TEXT("mercy")) return TEXT("you were nearly finished, and it let go");
		return nullptr;
	}

	struct FLeverWords
	{
		const TCHAR* Key;
		const TCHAR* Against;
		const TCHAR* Easing;
		/** Whether a rising value works against the walker. */
		bool bUpIsAgainst;
	};

	const FLeverWords Levers[] = {
		{ TEXT("crowd"), TEXT("crowded trees became harder to kill"), TEXT("crowded trees die easily again"), true },
		{ TEXT("fertility"), TEXT("more trees are born"), TEXT("fewer trees are born"), true },
		{ TEXT("spread"), TEXT("you must range further before the wall eases"), TEXT("the wall eases more readily"), true },
		{ TEXT("edge"), TEXT("planting at the wall opens less space"), TEXT("planting at the wall opens space again"), false },
		{ TEXT("area"), TEXT("each seed opens less space"), TEXT("seeds open as much space as before"), false },
		{ TEXT("shrink"), TEXT("the wall closes faster"), TEXT("the wall closes more slowly"), true },
	};

	FString Odds(const TArray<double>& Chances)
	{
		TArray<FString> Parts;
		for (int32 Neighbours = 0; Neighbours < Chances.Num(); ++Neighbours)
		{
			if (Chances[Neighbours] > 0.0)
			{
				Parts.Add(FString::Printf(TEXT("%d neighbours %d%%"), Neighbours, FMath::RoundToInt32(Chances[Neighbours] * 100.0)));
			}
		}
		return Parts.Num() > 0 ? FString::Join(Parts, TEXT(", ")) : FString(TEXT("none"));
	}

	UForestLink* GetLink(const UUserWidget* Widget)
	{
		const UGameInstance* GameInstance = Widget ? Widget->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}
}

FString UForestEndScreen::LawLine(const FForestLawChange& Change)
{
	FString Words = Change.Lever;
	for (const FLeverWords& Lever : Levers)
	{
		if (Change.Lever == Lever.Key)
		{
			const bool bAgainst = (Change.To > Change.From) == Lever.bUpIsAgainst;
			Words = bAgainst ? Lever.Against : Lever.Easing;
			break;
		}
	}
	const TCHAR* Why = Because(Change.Because);
	return FString::Printf(TEXT("generation %d: %s, so %s (%s to %s)"), Change.Gen, Why ? Why : *Change.Because, *Words, *JsNumber(Change.From), *JsNumber(Change.To));
}

UTextBlock* UForestEndScreen::MakeText(int32 Size, const FLinearColor& Color, bool bWrap)
{
	UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	FSlateFontInfo Font = Text->GetFont();
	Font.Size = Size;
	Text->SetFont(Font);
	Text->SetColorAndOpacity(FSlateColor(Color));
	Text->SetAutoWrapText(bWrap);
	return Text;
}

TSharedRef<SWidget> UForestEndScreen::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
		WidgetTree->RootWidget = Root;

		// Connection status, top left. Hidden while everything is fine.
		Status = MakeText(14, Dim, false);
		if (UOverlaySlot* StatusSlot = Root->AddChildToOverlay(Status))
		{
			StatusSlot->SetHorizontalAlignment(HAlign_Left);
			StatusSlot->SetVerticalAlignment(VAlign_Top);
			StatusSlot->SetPadding(FMargin(24.f, 20.f));
		}

		// The end card covers the whole view.
		Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
		Card->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.86f));
		Card->SetHorizontalAlignment(HAlign_Center);
		Card->SetVerticalAlignment(VAlign_Center);
		if (UOverlaySlot* CardSlot = Root->AddChildToOverlay(Card))
		{
			CardSlot->SetHorizontalAlignment(HAlign_Fill);
			CardSlot->SetVerticalAlignment(VAlign_Fill);
		}

		USizeBox* Column = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("Column"));
		Column->SetWidthOverride(980.f);
		Card->SetContent(Column);

		UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
		Column->SetContent(Lines);

		const auto AddLine = [Lines](UTextBlock* Text, float SpaceBelow)
		{
			if (UVerticalBoxSlot* LineSlot = Lines->AddChildToVerticalBox(Text))
			{
				LineSlot->SetPadding(FMargin(0.f, 0.f, 0.f, SpaceBelow));
			}
		};

		Title = MakeText(40, Pale, false);
		Subtitle = MakeText(16, Dim, true);
		Stats = MakeText(17, Pale, true);
		Law = MakeText(15, Pale, true);
		Hint = MakeText(14, Dim, false);
		AddLine(Title, 10.f);
		AddLine(Subtitle, 26.f);
		AddLine(Stats, 26.f);
		AddLine(Law, 26.f);
		AddLine(Hint, 0.f);

		Card->SetVisibility(ESlateVisibility::Collapsed);
		Status->SetVisibility(ESlateVisibility::Collapsed);
	}
	return Super::RebuildWidget();
}

void UForestEndScreen::NativeConstruct()
{
	Super::NativeConstruct();

	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &UForestEndScreen::HandleSnapshot);
		Link->OnOver.AddUObject(this, &UForestEndScreen::HandleOver);
		Link->OnStateChanged.AddUObject(this, &UForestEndScreen::RefreshStatus);
	}
	RefreshStatus();
}

void UForestEndScreen::NativeDestruct()
{
	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnOver.RemoveAll(this);
		Link->OnStateChanged.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UForestEndScreen::RefreshStatus()
{
	if (!Status)
	{
		return;
	}
	const UForestLink* Link = GetLink(this);
	FString Text;
	if (!Link)
	{
		Text = TEXT("ForestLink is missing");
	}
	else if (Link->HasEnded())
	{
		Text = TEXT("The replay has ended");
	}
	else if (!Link->IsConnected())
	{
		Text = FString::Printf(TEXT("Connecting to the mind server...  %s\nRun node server.js in the forest folder first"), *Link->GetUrl());
	}
	else if (!Link->IsLive())
	{
		Text = TEXT("Replay");
	}
	else if (!Link->IsPlayer())
	{
		Text = TEXT("Watching (someone else is walking)");
	}
	Status->SetText(FText::FromString(Text));
	Status->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UForestEndScreen::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	// A new forest hides the card; joining a walk that is already over shows it again.
	HandleOver(Snapshot.Over);
	RefreshStatus();
}

void UForestEndScreen::HandleOver(const FForestOver& Over)
{
	if (!Card)
	{
		return;
	}
	// The walk that ends at the door does not end on a card: beyond the door is a room, and Yasmine (AForestEnding).
	// (So the law is no longer read out there. It is still in the message; nothing shows it for now.)
	if (!Over.bValid || Over.Reason == TEXT("door"))
	{
		Card->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const bool bDoor = Over.Reason == TEXT("door");
	Title->SetText(FText::FromString(bDoor ? TEXT("You found the door") : TEXT("The space collapsed")));
	Subtitle->SetText(FText::FromString(bDoor
		? TEXT("You walked through the door and touched the law behind this forest. The walk is over.")
		: TEXT("The walk is over. It has been recorded and can be replayed.")));

	FString StatsText;
	StatsText += FString::Printf(TEXT("Walked        %d min %d s, %d generations\n"), Over.Seconds / 60, Over.Seconds % 60, Over.Gen);
	StatsText += FString::Printf(TEXT("Distance      %d cells\n"), Over.Distance);
	StatsText += FString::Printf(TEXT("Widest space  radius %s cells\n"), *JsNumber(Over.Peak));
	StatsText += FString::Printf(TEXT("Seeds         you %d, the kin %d\n"), Over.PlantedHuman, Over.PlantedAi);
	StatsText += FString::Printf(TEXT("Held fast     %d s, pushed at trees %d times\n"), Over.Blocked, Over.Pushes);
	StatsText += FString::Printf(TEXT("Rescues       %d tried, %d after which you walked free, %d failed\n"), Over.RescueTries, Over.RescueFreed, Over.RescueFailed);
	StatsText += FString::Printf(TEXT("Its last mood pleasure %s, arousal %s, dominance %s, frustration %s"),
		*JsNumber(Over.MindP), *JsNumber(Over.MindA), *JsNumber(Over.MindD), *JsNumber(Over.MindFrus));
	Stats->SetText(FText::FromString(StatsText));

	// What the secret law did, in words: only for the one who reaches the door.
	FString LawText;
	if (bDoor && Over.bHasLaw)
	{
		LawText = FString::Printf(TEXT("It was working against you all along: it changed itself %d times in this walk"), Over.History.Num());
		if (Over.ImpJumps > 0)
		{
			LawText += FString::Printf(TEXT(", and the door fled from you %d times"), Over.ImpJumps);
		}
		LawText += TEXT("\n");
		if (Over.History.Num() == 0)
		{
			LawText += TEXT("\nIt had not yet changed anything.");
		}
		const int32 First = FMath::Max(0, Over.History.Num() - FMath::Max(1, MaxLawLines));
		if (First > 0)
		{
			LawText += FString::Printf(TEXT("\n... (%d earlier changes not shown)"), First);
		}
		for (int32 I = First; I < Over.History.Num(); ++I)
		{
			LawText += TEXT("\n") + LawLine(Over.History[I]);
		}
		LawText += FString::Printf(TEXT("\n\nThe law at the end. Born with: %s. Survives with: %s"), *Odds(Over.PBirth), *Odds(Over.PSurvive));
	}
	Law->SetText(FText::FromString(LawText));
	Law->SetVisibility(LawText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	const UForestLink* Link = GetLink(this);
	const bool bCanRestart = Link && Link->IsLive() && Link->IsPlayer();
	Hint->SetText(FText::FromString(bCanRestart ? TEXT("Press R for a new forest") : TEXT("")));

	Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}
