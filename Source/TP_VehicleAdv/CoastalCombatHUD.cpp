#include "CoastalCombatHUD.h"

#include "CoastalCombatComponent.h"
#include "TP_VehicleAdvPawn.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "Kismet/GameplayStatics.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"

namespace
{
	void DrawPanel(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		const FVector2D& Position,
		const FVector2D& Size,
		const FLinearColor& Color)
	{
		const float Radius = FMath::Min(Size.X, Size.Y) * 0.5f;
		const FSlateRoundedBoxBrush Brush(FLinearColor::White, Radius);
		FSlateDrawElement::MakeBox(
			Elements,
			Layer,
			Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
			&Brush,
			ESlateDrawEffect::None,
			Color);
	}

	void DrawPolyline(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		const TArray<FVector2D>& Points,
		float Thickness,
		const FLinearColor& Color)
	{
		FSlateDrawElement::MakeLines(
			Elements,
			Layer,
			Geometry.ToPaintGeometry(),
			Points,
			ESlateDrawEffect::None,
			Color,
			true,
			Thickness);
	}

	void DrawRing(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		const FVector2D& Center,
		float Radius,
		float Thickness,
		const FLinearColor& Color)
	{
		TArray<FVector2D> Points;
		Points.Reserve(49);
		for (int32 Index = 0; Index <= 48; ++Index)
		{
			const float Angle = 2.0f * PI * static_cast<float>(Index) / 48.0f;
			Points.Emplace(
				Center.X + FMath::Cos(Angle) * Radius,
				Center.Y + FMath::Sin(Angle) * Radius);
		}
		DrawPolyline(Elements, Geometry, Layer, Points, Thickness, Color);
	}

	void DrawLabel(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		const FVector2D& Position,
		const FVector2D& Size,
		const FString& Value,
		float FontSize,
		const FLinearColor& Color)
	{
		FSlateDrawElement::MakeText(
			Elements,
			Layer,
			Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
			FText::FromString(Value),
			FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(FontSize)),
			ESlateDrawEffect::None,
			Color);
	}

	UCoastalCombatComponent* FindCombatData(const UUserWidget* Widget)
	{
		const APawn* Pawn = Widget ? Widget->GetOwningPlayerPawn() : nullptr;
		return Pawn ? Pawn->FindComponentByClass<UCoastalCombatComponent>() : nullptr;
	}

	void DrawRect(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		const FVector2D& Position,
		const FVector2D& Size,
		const FLinearColor& Color)
	{
		const FSlateColorBrush Brush(FLinearColor::White);
		FSlateDrawElement::MakeBox(
			Elements,
			Layer,
			Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
			&Brush,
			ESlateDrawEffect::None,
			Color);
	}

	void DrawCenteredText(
		FSlateWindowElementList& Elements,
		const FGeometry& Geometry,
		int32 Layer,
		float CenterX,
		float Top,
		const FString& Value,
		float FontSize,
		const FLinearColor& Color)
	{
		const float ApproxWidth = FMath::Max(1.0f, Value.Len() * FontSize * 0.56f);
		FSlateDrawElement::MakeText(
			Elements,
			Layer,
			Geometry.ToPaintGeometry(
				FVector2D(ApproxWidth, FontSize * 1.4f),
				FSlateLayoutTransform(FVector2D(CenterX - ApproxWidth * 0.5f, Top))),
			FText::FromString(Value),
			FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(FontSize)),
			ESlateDrawEffect::None,
			Color);
	}
}

int32 UCoastalCombatHUD::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	const int32 Result = Super::NativePaint(
		Args,
		AllottedGeometry,
		MyCullingRect,
		OutDrawElements,
		LayerId,
		InWidgetStyle,
		bParentEnabled);

	const FVector2D ViewSize = AllottedGeometry.GetLocalSize();
	const float Scale = ViewSize.Y / 945.0f;
	const float DesignWidth = ViewSize.X / Scale;
	const float RightEdge = DesignWidth - 24.0f;
	const FLinearColor PanelColor(0.025f, 0.035f, 0.06f, 0.84f);
	const FLinearColor White(0.98f, 0.99f, 1.0f, 1.0f);
	const FLinearColor Gold(1.0f, 0.69f, 0.08f, 1.0f);
	const FLinearColor ControlFill(0.035f, 0.045f, 0.075f, 0.82f);
	const FLinearColor ControlRim(0.88f, 0.92f, 1.0f, 0.9f);

	const UCoastalCombatComponent* Data = FindCombatData(this);
	const int32 CurrentScore = Data ? Data->Score : 0;
	const float CurrentDistanceKm = Data ? Data->DistanceMeters / 1000.0f : 0.0f;
	const int32 CurrentCoins = Data ? Data->WalletCoins : 2340;
	const int32 CurrentGems = Data ? Data->Gems : 45;
	const ERunState State = Data ? Data->RunState : ERunState::NotStarted;
	const int32 BestScore = Data ? Data->BestScore : 0;
	const int32 FinalScore = Data ? (Data->FinalScore > 0 ? Data->FinalScore : Data->Score) : 0;

	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, FVector2D(26.0f * Scale, 18.0f * Scale), FVector2D(86.0f * Scale, 84.0f * Scale), PanelColor);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(48.0f * Scale, 37.0f * Scale), FVector2D(10.0f * Scale, 45.0f * Scale), White);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(72.0f * Scale, 37.0f * Scale), FVector2D(10.0f * Scale, 45.0f * Scale), White);

	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, FVector2D(132.0f * Scale, 12.0f * Scale), FVector2D(310.0f * Scale, 48.0f * Scale), PanelColor);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(148.0f * Scale, 22.0f * Scale), FVector2D(110.0f * Scale, 30.0f * Scale), TEXT("SCORE"), 21.0f * Scale, White);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(285.0f * Scale, 15.0f * Scale), FVector2D(145.0f * Scale, 36.0f * Scale), FString::Printf(TEXT("%d"), CurrentScore), 31.0f * Scale, White);

	FString DistanceText = FString::Printf(TEXT("%.1f km"), CurrentDistanceKm);
	DistanceText.ReplaceInline(TEXT("."), TEXT(","));
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, FVector2D(132.0f * Scale, 68.0f * Scale), FVector2D(310.0f * Scale, 48.0f * Scale), PanelColor);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(148.0f * Scale, 78.0f * Scale), FVector2D(130.0f * Scale, 30.0f * Scale), TEXT("DISTANCE"), 19.0f * Scale, White);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, FVector2D(296.0f * Scale, 73.0f * Scale), FVector2D(136.0f * Scale, 36.0f * Scale), DistanceText, 28.0f * Scale, White);

	const FVector2D CoinsPanel(RightEdge - 420.0f * Scale, 24.0f * Scale);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, CoinsPanel, FVector2D(198.0f * Scale, 58.0f * Scale), PanelColor);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 2, CoinsPanel + FVector2D(8.0f, 5.0f) * Scale, FVector2D(48.0f * Scale, 48.0f * Scale), Gold);
	DrawRing(OutDrawElements, AllottedGeometry, Result + 3, (CoinsPanel + FVector2D(32.0f, 29.0f) * Scale), 18.0f * Scale, 2.0f * Scale, FLinearColor(1.0f, 0.9f, 0.38f, 1.0f));
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 3, CoinsPanel + FVector2D(18.0f, 9.0f) * Scale, FVector2D(30.0f * Scale, 36.0f * Scale), TEXT("★"), 26.0f * Scale, White);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, CoinsPanel + FVector2D(72.0f, 8.0f) * Scale, FVector2D(116.0f * Scale, 42.0f * Scale), FString::Printf(TEXT("%d"), CurrentCoins), 30.0f * Scale, White);

	const FVector2D GemsPanel(RightEdge - 200.0f * Scale, 24.0f * Scale);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, GemsPanel, FVector2D(200.0f * Scale, 58.0f * Scale), PanelColor);
	const TArray<FVector2D> GemOutline = {
		(GemsPanel + FVector2D(35.0f, 8.0f) * Scale),
		(GemsPanel + FVector2D(53.0f, 16.0f) * Scale),
		(GemsPanel + FVector2D(47.0f, 41.0f) * Scale),
		(GemsPanel + FVector2D(28.0f, 48.0f) * Scale),
		(GemsPanel + FVector2D(12.0f, 25.0f) * Scale),
		(GemsPanel + FVector2D(18.0f, 13.0f) * Scale),
		(GemsPanel + FVector2D(35.0f, 8.0f) * Scale)
	};
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 2, GemOutline, 3.0f * Scale, FLinearColor(0.96f, 0.35f, 1.0f, 1.0f));
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 2, {
		(GemsPanel + FVector2D(18.0f, 13.0f) * Scale),
		(GemsPanel + FVector2D(47.0f, 41.0f) * Scale),
		(GemsPanel + FVector2D(53.0f, 16.0f) * Scale)
	}, 2.0f * Scale, FLinearColor(0.96f, 0.35f, 1.0f, 0.9f));
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 2, GemsPanel + FVector2D(76.0f, 8.0f) * Scale, FVector2D(108.0f * Scale, 42.0f * Scale), FString::Printf(TEXT("%d"), CurrentGems), 30.0f * Scale, White);

	const float ControlsY = 738.0f * Scale;
	const FVector2D LeftButton(32.0f * Scale, ControlsY);
	const FVector2D RightButton(228.0f * Scale, ControlsY);
	const FVector2D SteeringSize(180.0f * Scale, 180.0f * Scale);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, LeftButton, SteeringSize, ControlFill);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, RightButton, SteeringSize, ControlFill);
	DrawRing(OutDrawElements, AllottedGeometry, Result + 2, LeftButton + SteeringSize * 0.5f, 86.0f * Scale, 3.0f * Scale, ControlRim);
	DrawRing(OutDrawElements, AllottedGeometry, Result + 2, RightButton + SteeringSize * 0.5f, 86.0f * Scale, 3.0f * Scale, ControlRim);
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 3, {
		LeftButton + FVector2D(111.0f, 42.0f) * Scale,
		LeftButton + FVector2D(53.0f, 90.0f) * Scale,
		LeftButton + FVector2D(111.0f, 138.0f) * Scale
	}, 13.0f * Scale, White);
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 3, {
		RightButton + FVector2D(69.0f, 42.0f) * Scale,
		RightButton + FVector2D(127.0f, 90.0f) * Scale,
		RightButton + FVector2D(69.0f, 138.0f) * Scale
	}, 13.0f * Scale, White);

	const FVector2D FireButton(RightEdge - 198.0f * Scale, 522.0f * Scale);
	const FVector2D NitroButton(RightEdge - 222.0f * Scale, 714.0f * Scale);
	const FVector2D FireSize(168.0f * Scale, 154.0f * Scale);
	const FVector2D NitroSize(192.0f * Scale, 194.0f * Scale);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, FireButton, FireSize, ControlFill);
	DrawPanel(OutDrawElements, AllottedGeometry, Result + 1, NitroButton, NitroSize, ControlFill);
	DrawRing(OutDrawElements, AllottedGeometry, Result + 2, FireButton + FireSize * 0.5f, 74.0f * Scale, 3.0f * Scale, ControlRim);
	DrawRing(OutDrawElements, AllottedGeometry, Result + 2, NitroButton + NitroSize * 0.5f, 94.0f * Scale, 3.0f * Scale, ControlRim);
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 3, {
		FireButton + FVector2D(39.0f, 105.0f) * Scale,
		FireButton + FVector2D(62.0f, 86.0f) * Scale,
		FireButton + FVector2D(91.0f, 56.0f) * Scale,
		FireButton + FVector2D(115.0f, 34.0f) * Scale,
		FireButton + FVector2D(130.0f, 29.0f) * Scale,
		FireButton + FVector2D(125.0f, 46.0f) * Scale,
		FireButton + FVector2D(100.0f, 75.0f) * Scale,
		FireButton + FVector2D(73.0f, 103.0f) * Scale
	}, 7.0f * Scale, White);
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 3, {
		FireButton + FVector2D(62.0f, 86.0f) * Scale,
		FireButton + FVector2D(57.0f, 111.0f) * Scale,
		FireButton + FVector2D(78.0f, 97.0f) * Scale
	}, 5.0f * Scale, White);
	DrawLabel(OutDrawElements, AllottedGeometry, Result + 3, FireButton + FVector2D(103.0f, 113.0f) * Scale, FVector2D(49.0f * Scale, 29.0f * Scale), TEXT("∞"), 24.0f * Scale, White);

	const FVector2D BottlePosition = NitroButton + FVector2D(64.0f, 39.0f) * Scale;
	const FVector2D BottleSize(62.0f * Scale, 116.0f * Scale);
	const FSlateRoundedBoxBrush BottleBrush(FLinearColor::White, 18.0f * Scale);
	FSlateDrawElement::MakeRotatedBox(
		OutDrawElements,
		Result + 3,
		AllottedGeometry.ToPaintGeometry(BottleSize, FSlateLayoutTransform(BottlePosition)),
		&BottleBrush,
		ESlateDrawEffect::None,
		0.42f,
		FVector2D(BottleSize.X * 0.5f, BottleSize.Y * 0.5f),
		FSlateDrawElement::RelativeToElement,
		FLinearColor(0.05f, 0.73f, 1.0f, 1.0f));
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 4, {
		NitroButton + FVector2D(92.0f, 92.0f) * Scale,
		NitroButton + FVector2D(112.0f, 75.0f) * Scale,
		NitroButton + FVector2D(124.0f, 65.0f) * Scale
	}, 5.0f * Scale, White);
	DrawPolyline(OutDrawElements, AllottedGeometry, Result + 4, {
		NitroButton + FVector2D(102.0f, 111.0f) * Scale,
		NitroButton + FVector2D(122.0f, 94.0f) * Scale,
		NitroButton + FVector2D(134.0f, 84.0f) * Scale
	}, 5.0f * Scale, White);

	if (State != ERunState::Playing)
	{
		const float CenterX = ViewSize.X * 0.5f;
		const float CenterY = ViewSize.Y * 0.5f;
		const int32 OverlayLayer = Result + 8;
		const FLinearColor TitleGold(1.0f, 0.69f, 0.08f, 1.0f);
		const FLinearColor DangerRed(1.0f, 0.3f, 0.25f, 1.0f);

		DrawRect(OutDrawElements, AllottedGeometry, OverlayLayer, FVector2D::ZeroVector, ViewSize, FLinearColor(0.01f, 0.02f, 0.05f, 0.80f));
		DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY - 150.0f * Scale, TEXT("VICTOR EXTREME"), 84.0f * Scale, TitleGold);

		if (State == ERunState::NotStarted)
		{
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY + 20.0f * Scale, TEXT("TAP TO START"), 54.0f * Scale, White);
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY + 110.0f * Scale, FString::Printf(TEXT("TOP SCORE  %d"), BestScore), 42.0f * Scale, White);
		}
		else
		{
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY - 20.0f * Scale, TEXT("RUN OVER"), 64.0f * Scale, DangerRed);
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY + 70.0f * Scale, FString::Printf(TEXT("SCORE  %d"), FinalScore), 48.0f * Scale, White);
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY + 140.0f * Scale, FString::Printf(TEXT("TOP SCORE  %d"), BestScore), 42.0f * Scale, TitleGold);
			DrawCenteredText(OutDrawElements, AllottedGeometry, OverlayLayer + 1, CenterX, CenterY + 230.0f * Scale, TEXT("TAP TO RESTART"), 42.0f * Scale, White);
		}

		return OverlayLayer + 1;
	}

	return Result + 4;
}

FReply UCoastalCombatHUD::NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	const FVector2D Position = InGeometry.AbsoluteToLocal(InGestureEvent.GetScreenSpacePosition());
	const FVector2D Size = InGeometry.GetLocalSize();

	if (UCoastalCombatComponent* Data = FindCombatData(this))
	{
		if (Data->RunState == ERunState::NotStarted)
		{
			Data->StartRun();
			return FReply::Handled();
		}
		if (Data->RunState == ERunState::GameOver)
		{
			Data->RestartRun();
			return FReply::Handled();
		}
	}

	if (Position.Y > Size.Y * 0.76f && Position.X < Size.X * 0.27f)
	{
		ActiveSteeringControl = Position.X < Size.X * 0.14f ? ETouchControl::Left : ETouchControl::Right;
		if (ATP_VehicleAdvPawn* Pawn = Cast<ATP_VehicleAdvPawn>(GetOwningPlayerPawn()))
		{
			Pawn->DoSteering(ActiveSteeringControl == ETouchControl::Left ? -1.0f : 1.0f);
		}
	}
	else if (Position.X > Size.X * 0.84f && Position.Y > Size.Y * 0.72f)
	{
		if (UCoastalCombatComponent* Data = FindCombatData(this))
		{
			Data->ActivateNitro();
		}
	}
	else if (Position.X > Size.X * 0.84f && Position.Y > Size.Y * 0.48f)
	{
		if (UCoastalCombatComponent* Data = FindCombatData(this))
		{
			Data->FireWeapon();
		}
	}
	else if (Position.X < Size.X * 0.08f && Position.Y < Size.Y * 0.12f)
	{
		if (APlayerController* PC = GetOwningPlayer())
		{
			PC->SetPause(!UGameplayStatics::IsGamePaused(this));
		}
	}

	return FReply::Handled();
}

FReply UCoastalCombatHUD::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent)
{
	if (ActiveSteeringControl != ETouchControl::None)
	{
		if (ATP_VehicleAdvPawn* Pawn = Cast<ATP_VehicleAdvPawn>(GetOwningPlayerPawn()))
		{
			Pawn->DoSteering(0.0f);
		}
		ActiveSteeringControl = ETouchControl::None;
	}

	return FReply::Handled();
}
