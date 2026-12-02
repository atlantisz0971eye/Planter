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
#include "ForestOptions.h"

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

	// Every line here is written in the language being shown (Forest::Say), at the moment it is written.
	const TCHAR* Because(const FString& Key)
	{
		if (Key == TEXT("push")) return Forest::Say(TEXT("you pushed your way through the trees"), TEXT("你推树推开了路"));
		if (Key == TEXT("rescue")) return Forest::Say(TEXT("the kin's rescue worked"), TEXT("Yasmine 的解救奏效了"));
		if (Key == TEXT("roam")) return Forest::Say(TEXT("you ranged so wide the wall could hardly hold you"), TEXT("你走得太开阔，雾几乎压不住你"));
		if (Key == TEXT("edge")) return Forest::Say(TEXT("you planted at the wall to push it out"), TEXT("你在雾边播种来撑开空间"));
		if (Key == TEXT("grow")) return Forest::Say(TEXT("the space was growing"), TEXT("空间在变大"));
		if (Key == TEXT("sparse")) return Forest::Say(TEXT("the forest was thin and you walked too freely"), TEXT("林子太稀，你走得太自在"));
		if (Key == TEXT("mercy")) return Forest::Say(TEXT("you were nearly finished, and it let go"), TEXT("你快撑不住了，它松了手"));
		return nullptr;
	}

	struct FLeverWords
	{
		const TCHAR* Key;
		const TCHAR* Against;
		const TCHAR* Easing;
		const TCHAR* AgainstChinese;
		const TCHAR* EasingChinese;
		/** Whether a rising value works against the walker. */
		bool bUpIsAgainst;
	};

	const FLeverWords Levers[] = {
		{ TEXT("crowd"), TEXT("crowded trees became harder to kill"), TEXT("crowded trees die easily again"), TEXT("拥挤的树更难死去"), TEXT("拥挤的树又容易死了"), true },
		{ TEXT("fertility"), TEXT("more trees are born"), TEXT("fewer trees are born"), TEXT("更多的树出生"), TEXT("出生的树变少"), true },
		{ TEXT("spread"), TEXT("you must range further before the wall eases"), TEXT("the wall eases more readily"), TEXT("要走得更远，雾才肯松"), TEXT("雾更容易松"), true },
		{ TEXT("edge"), TEXT("planting at the wall opens less space"), TEXT("planting at the wall opens space again"), TEXT("雾边播种撑开的空间变少"), TEXT("雾边播种又能撑开空间"), false },
		{ TEXT("area"), TEXT("each seed opens less space"), TEXT("seeds open as much space as before"), TEXT("每颗种子撑开的空间变少"), TEXT("种子撑开的空间恢复"), false },
		{ TEXT("shrink"), TEXT("the wall closes faster"), TEXT("the wall closes more slowly"), TEXT("雾收得更快"), TEXT("雾收得慢了"), true },
	};

	FString Odds(const TArray<double>& Chances)
	{
		TArray<FString> Parts;
		for (int32 Neighbours = 0; Neighbours < Chances.Num(); ++Neighbours)
		{
			if (Chances[Neighbours] > 0.0)
			{
				const int32 Percent = FMath::RoundToInt32(Chances[Neighbours] * 100.0);
				Parts.Add(Forest::Chinese() ? FString::Printf(TEXT("%d 个邻居 %d%%"), Neighbours, Percent) : FString::Printf(TEXT("%d neighbours %d%%"), Neighbours, Percent));
			}
		}
		return Parts.Num() > 0 ? FString::Join(Parts, Forest::Say(TEXT(", "), TEXT("，"))) : FString(Forest::Say(TEXT("none"), TEXT("无")));
	}
	UForestLink* GetLink(const UUserWidget* Widget)
	{
		const UGameInstance* GameInstance = Widget ? Widget->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}
}

FString UForestEndScreen::LawLine(const FForestLawChange& Change)
{
	const bool bChinese = Forest::Chinese();
	FString Words = Change.Lever;
	for (const FLeverWords& Lever : Levers)
	{
		if (Change.Lever == Lever.Key)
		{
			const bool bAgainst = (Change.To > Change.From) == Lever.bUpIsAgainst;
			Words = bAgainst ? (bChinese ? Lever.AgainstChinese : Lever.Against) : (bChinese ? Lever.EasingChinese : Lever.Easing);
			break;
		}
	}
	const TCHAR* Why = Because(Change.Because);
	return bChinese
		? FString::Printf(TEXT("第 %d 代 · %s → %s（%s → %s）"), Change.Gen, Why ? Why : *Change.Because, *Words, *JsNumber(Change.From), *JsNumber(Change.To))
		: FString::Printf(TEXT("generation %d: %s, so %s (%s to %s)"), Change.Gen, Why ? Why : *Change.Because, *Words, *JsNumber(Change.From), *JsNumber(Change.To));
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
		Text = Forest::Say(TEXT("The replay has ended"), TEXT("回放结束"));
	}
	else if (!Link->IsConnected())
	{
		Text = Forest::Chinese()
			? FString::Printf(TEXT("正在连接心智服务器…  %s\n请先在 forest 文件夹里运行 node server.js"), *Link->GetUrl())
			: FString::Printf(TEXT("Connecting to the mind server...  %s\nRun node server.js in the forest folder first"), *Link->GetUrl());
	}
	else if (!Link->IsLive())
	{
		Text = Forest::Say(TEXT("Replay"), TEXT("回放"));
	}
	else if (!Link->IsPlayer())
	{
		Text = Forest::Say(TEXT("Watching (someone else is walking)"), TEXT("观看（已经有人在行走）"));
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
	const bool bChinese = Forest::Chinese();
	Title->SetText(FText::FromString(bDoor ? Forest::Say(TEXT("You found the door"), TEXT("你找到了门")) : Forest::Say(TEXT("The fog closed"), TEXT("雾合拢了"))));
	Subtitle->SetText(FText::FromString(bDoor
		? Forest::Say(TEXT("You walked through the door and touched the law behind this forest. The walk is over."), TEXT("你走进了门，触碰到了这片森林背后的法则。这次行走结束。"))
		: Forest::Say(TEXT("The walk is over. It has been recorded and can be replayed."), TEXT("这次行走结束。录制已经保存，可以回放。"))));

	FString StatsText;
	if (bChinese)
	{
		StatsText += FString::Printf(TEXT("走了　　　%d 分 %d 秒 · %d 代\n"), Over.Seconds / 60, Over.Seconds % 60, Over.Gen);
		StatsText += FString::Printf(TEXT("路程　　　%d 格\n"), Over.Distance);
		StatsText += FString::Printf(TEXT("空间最大　半径 %s 格\n"), *JsNumber(Over.Peak));
		StatsText += FString::Printf(TEXT("种子　　　你 %d · Yasmine %d\n"), Over.PlantedHuman, Over.PlantedAi);
		StatsText += FString::Printf(TEXT("被困　　　%d 秒 · 推树 %d 次\n"), Over.Blocked, Over.Pushes);
		StatsText += FString::Printf(TEXT("解救　　　%d 次，之后走出 %d，失败 %d\n"), Over.RescueTries, Over.RescueFreed, Over.RescueFailed);
		StatsText += FString::Printf(TEXT("她最后的情绪　愉悦 %s · 唤醒 %s · 支配 %s · 挫败 %s"),
			*JsNumber(Over.MindP), *JsNumber(Over.MindA), *JsNumber(Over.MindD), *JsNumber(Over.MindFrus));
	}
	else
	{
		StatsText += FString::Printf(TEXT("Walked        %d min %d s, %d generations\n"), Over.Seconds / 60, Over.Seconds % 60, Over.Gen);
		StatsText += FString::Printf(TEXT("Distance      %d cells\n"), Over.Distance);
		StatsText += FString::Printf(TEXT("Widest space  radius %s cells\n"), *JsNumber(Over.Peak));
		StatsText += FString::Printf(TEXT("Seeds         you %d, Yasmine %d\n"), Over.PlantedHuman, Over.PlantedAi);
		StatsText += FString::Printf(TEXT("Held fast     %d s, pushed at trees %d times\n"), Over.Blocked, Over.Pushes);
		StatsText += FString::Printf(TEXT("Rescues       %d tried, %d after which you walked free, %d failed\n"), Over.RescueTries, Over.RescueFreed, Over.RescueFailed);
		StatsText += FString::Printf(TEXT("Her last mood pleasure %s, arousal %s, dominance %s, frustration %s"),
			*JsNumber(Over.MindP), *JsNumber(Over.MindA), *JsNumber(Over.MindD), *JsNumber(Over.MindFrus));
	}
	Stats->SetText(FText::FromString(StatsText));

	// What the secret law did, in words: only for the one who reaches the door.
	FString LawText;
	if (bDoor && Over.bHasLaw)
	{
		LawText = bChinese
			? FString::Printf(TEXT("它一直在对抗你们：这一局里它调整了 %d 次"), Over.History.Num())
			: FString::Printf(TEXT("It was working against you all along: it changed itself %d times in this walk"), Over.History.Num());
		if (Over.ImpJumps > 0)
		{
			LawText += bChinese
				? FString::Printf(TEXT("，门从你面前逃走了 %d 次"), Over.ImpJumps)
				: FString::Printf(TEXT(", and the door fled from you %d times"), Over.ImpJumps);
		}
		LawText += TEXT("\n");
		if (Over.History.Num() == 0)
		{
			LawText += Forest::Say(TEXT("\nIt had not yet changed anything."), TEXT("\n它还没来得及改变什么。"));
		}
		const int32 First = FMath::Max(0, Over.History.Num() - FMath::Max(1, MaxLawLines));
		if (First > 0)
		{
			LawText += bChinese ? FString::Printf(TEXT("\n……（更早的 %d 次没有列出）"), First) : FString::Printf(TEXT("\n... (%d earlier changes not shown)"), First);
		}
		for (int32 I = First; I < Over.History.Num(); ++I)
		{
			LawText += TEXT("\n") + LawLine(Over.History[I]);
		}
		LawText += bChinese
			? FString::Printf(TEXT("\n\n最后的法则 · 出生：%s；存活：%s"), *Odds(Over.PBirth), *Odds(Over.PSurvive))
			: FString::Printf(TEXT("\n\nThe law at the end. Born with: %s. Survives with: %s"), *Odds(Over.PBirth), *Odds(Over.PSurvive));
	}
	Law->SetText(FText::FromString(LawText));
	Law->SetVisibility(LawText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	const UForestLink* Link = GetLink(this);
	const bool bCanRestart = Link && Link->IsLive() && Link->IsPlayer();
	const TCHAR* Keys = Forest::UsingPad()
		? Forest::Say(TEXT("Press Y for a new forest, MENU for the menu"), TEXT("按 Y 换一片林子，菜单键打开菜单"))
		: Forest::Say(TEXT("Press R for a new forest, Tab for the menu"), TEXT("按 R 换一片林子，Tab 打开菜单"));
	Hint->SetText(FText::FromString(bCanRestart ? Keys : TEXT("")));
	Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}
