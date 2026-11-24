// The only UI in the game: a quiet line while the mind server is unreachable, and the card shown when a walk ends.
// Nothing about the rules is shown during play; the secret law is revealed only to the one who reaches the door.
// Built in C++ (no Widget Blueprint needed). Text is ported from forest/web/client.js: showOver(), lawLine(), revealLaw().

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ForestTypes.h"
#include "ForestEndScreen.generated.h"

class UBorder;
class UTextBlock;

UCLASS()
class PLANTER_API UForestEndScreen : public UUserWidget
{
	GENERATED_BODY()

public:
	/** How many of the law's adjustments to list (the most recent ones). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	int32 MaxLawLines = 12;

	static FString LawLine(const FForestLawChange& Change);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleOver(const FForestOver& Over);
	void RefreshStatus();
	UTextBlock* MakeText(int32 Size, const FLinearColor& Color, bool bWrap);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Card;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Title;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Subtitle;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Stats;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Law;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Hint;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Status;
};
