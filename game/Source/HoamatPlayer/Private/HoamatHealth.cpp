#include "HoamatHealth.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "HoamatPlayerSettings.h"

UHoamatHealth::UHoamatHealth()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.25f;
}

void UHoamatHealth::BeginPlay()
{
	Super::BeginPlay();
	GetOwner()->OnTakeAnyDamage.AddDynamic(this, &UHoamatHealth::OnDamage);
}

bool UHoamatHealth::IsProtected(const AActor* Actor)
{
	static const FName Tag(TEXT("Protected"));
	const UHoamatHealth* Found = Actor ? Actor->FindComponentByClass<UHoamatHealth>() : nullptr;
	return Actor && (Actor->ActorHasTag(Tag) || (Found && Found->bProtected));
}

void UHoamatHealth::OnDamage(AActor* Damaged, float Damage, const UDamageType* Type, AController* Instigator, AActor* Causer)
{
	AActor* By = Instigator && Instigator->GetPawn() ? Instigator->GetPawn() : Causer;
	Hurt(Damage, By);
}

void UHoamatHealth::Set(float NewHealth)
{
	Health = FMath::Clamp(NewHealth, 0.f, 100.f);
}

void UHoamatHealth::Hurt(float Amount, AActor* By)
{
	if (bProtected || Amount <= 0 || IsOut())
	{
		return;
	}
	SinceHurt = 0;
	Set(Health - Amount);
	OnHurt.Broadcast(*this, Amount, By);
	if (IsOut())
	{
		OnKnockedOut.Broadcast(*this, By);
	}
}

void UHoamatHealth::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function)
{
	Super::TickComponent(DeltaTime, TickType, Function);
	const FHoamatHealthSettings& Settings = FHoamatPlayerSettings::Get().Health;
	SinceHurt += DeltaTime;
	if (!IsOut() && Health < Settings.RecoverTo && SinceHurt > Settings.RecoverAfter)
	{
		Set(FMath::Min(Settings.RecoverTo, Health + Settings.RecoverPerSecond * DeltaTime));
	}
}
