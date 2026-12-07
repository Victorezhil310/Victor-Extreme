#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CoastalCombatHUD.generated.h"

struct FPointerEvent;
class FSlateWindowElementList;
class ATP_VehicleAdvPawn;

UCLASS()
class UCoastalCombatHUD : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

protected:
	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;

private:
	enum class ETouchControl : uint8
	{
		None,
		Left,
		Right
	};

	ETouchControl ActiveSteeringControl = ETouchControl::None;
};
