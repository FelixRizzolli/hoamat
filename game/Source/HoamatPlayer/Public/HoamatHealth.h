#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatHealth.generated.h"

class UHoamatHealth;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHoamatHurt, UHoamatHealth& /*Health*/, float /*Amount*/, AActor* /*By*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatKnockedOut, UHoamatHealth& /*Health*/, AActor* /*By*/);

/**
 * How well somebody is. Takes the engine's own damage (UGameplayStatics::ApplyDamage and friends) of its
 * actor. Nobody dies: without health a person is out cold for a while and gets up again with a headache.
 */
UCLASS(ClassGroup = Hoamat, meta = (BlueprintSpawnableComponent))
class HOAMATPLAYER_API UHoamatHealth : public UActorComponent
{
	GENERATED_BODY()

public:
	UHoamatHealth();

	/**
	 * For children and everybody else who must never be harmed: takes no damage, never falls, is no target
	 * for fists and thrown things, and a vehicle with such a person in it cannot be taken.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health")
	bool bProtected = false;

	/** 0 to 100 */
	UFUNCTION(BlueprintPure, Category = "Health")
	float Get() const { return Health; }

	UFUNCTION(BlueprintCallable, Category = "Health")
	void Set(float NewHealth);

	/** Food, a coffee, a night in bed */
	UFUNCTION(BlueprintCallable, Category = "Health")
	void Heal(float Amount) { Set(Health + Amount); }

	UFUNCTION(BlueprintCallable, Category = "Health")
	void Hurt(float Amount, AActor* By);

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsOut() const { return Health <= 0; }

	FHoamatHurt OnHurt;
	FHoamatKnockedOut OnKnockedOut;

	/** Must not be attacked: has a protected UHoamatHealth or the actor tag "Protected" */
	static bool IsProtected(const AActor* Actor);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function) override;

protected:
	virtual void BeginPlay() override;

private:
	float Health = 100;
	float SinceHurt = 0;

	UFUNCTION()
	void OnDamage(AActor* Damaged, float Damage, const UDamageType* Type, AController* Instigator, AActor* Causer);
};
