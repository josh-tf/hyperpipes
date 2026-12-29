// In-game checks, compiled only into scripts/self-test.sh builds (HYPERPIPES_SELFTEST=1). On a fresh dedicated server, about 5 s after
// the world starts: builds Flux pipes for made-up players and Hyper Valves, splits and merges some, puts them in a blueprint and places
// it, and logs "SELFTEST pass/FAIL" lines, ending with "SELFTEST done". On a save made after that and loaded again, checks every limit
// came back, ending with "SELFTEST loaded". Never ship it.
#include "FGBlueprintFunctionLibrary.h"
#include "FGCharacterPlayer.h"
#include "FGConstructDisqualifier.h"
#include "FGDismantleInterface.h"

struct FHyperpipesSelfTest
{
    static void Check(bool bPass, const FString &What) { UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What); }
    /** The limit the simulation uses, not just the one on record. */
    static int32 Rate(const AFGBuildablePipeline *Pipe) { return Pipe ? FMath::RoundToInt(const_cast<AFGBuildablePipeline *>(Pipe)->GetFluidBox()->FlowLimit * 60.f) : -1; }
    static void Runs(const AFGBuildablePipeline *Pipe, int32 Want, const TCHAR *What)
    {
        const bool bAll = Pipe && Rate(Pipe) == Want && FMath::RoundToInt(CurrentPerMinute(Pipe)) == Want && FMath::RoundToInt(Pipe->GetFlowLimit() * 60.f) == Want;
        Check(bAll, FString::Printf(TEXT("%s: %d a minute (want %d)"), What, Rate(Pipe), Want));
    }
    static FString Settings(const AFGBuildablePipelinePump *Valve)
    {
        const FHyperpipesValveRecord *Known = ValveRecord(Valve);
        return !Known ? FString(TEXT("none")) : FString::Printf(TEXT("%.0f/%.0f%%"), Known->Limit * 60.f, Known->Threshold < 0.f ? -1.f : Known->Threshold * 100.f);
    }
    /** The game only makes handles for players who joined: this lays one out by hand (service, index into its player table). */
    static FPlayerInfoHandle Player(int32 Number)
    {
        struct { uint8 Service; int32 Index; } Raw{1, Number};
        static_assert(sizeof(Raw) == sizeof(FPlayerInfoHandle));
        FPlayerInfoHandle Handle;
        FMemory::Memcpy(&Handle, &Raw, sizeof(Raw));
        return Handle;
    }
    /** A 20 m Flux pipe, connected and marked with its builder after the "constructed" event, as the build gun does. */
    static AFGBuildablePipeline *Pipe(UWorld *World, const FVector &At, const FPlayerInfoHandle &By, AFGBuildablePipeline *After = nullptr)
    {
        const FTransform T(FRotator::ZeroRotator, At);
        auto *Out = Cast<AFGBuildablePipeline>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(FluxClass, T));
        if (!Out)
            return nullptr;
        const FVector Along(2000, 0, 0);
        *Out->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Along), FSplinePointData(Along, Along)};
        Out->FinishSpawning(T);
        if (After)
            Out->GetPipeConnection0()->SetConnection(After->GetPipeConnection1());
        Out->BuiltBy = By;
        return Out;
    }
    static AFGBuildablePipelinePump *Valve(UWorld *World, UClass *Class, const FVector &At)
    {
        const FTransform T(FRotator::ZeroRotator, At);
        AFGBuildable *Out = AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, T);
        if (Out)
            Out->FinishSpawning(T);
        return Cast<AFGBuildablePipelinePump>(Out);
    }
    static void Later(AHyperpipesSubsystem *Store, TFunction<void()> Then)
    {
        FTimerHandle Timer;
        Store->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Store, MoveTemp(Then)), 1.f, false);
    }
    static FString Joined(TArray<FString> List)
    {
        List.Sort();
        return FString::Join(List, TEXT(", "));
    }
    static void Typed()
    {
        const TPair<const TCHAR *, float> Cases[] = {
            {TEXT("7.5"), 8}, {TEXT("7,5"), 8}, {TEXT("1200"), 1200}, {TEXT("1,200"), 1200}, {TEXT("1.200"), 1200}, {TEXT("60 000"), 60000},
            {TEXT("60\u00A0000"), 60000}, {TEXT("60\u202F000"), 60000}, {TEXT("60'000"), 60000}, {TEXT("60\u2019000"), 60000}, {TEXT("1,234.4"), 1234},
            {TEXT("1.234,6"), 1235}, {TEXT("1,234,567"), 1234567}, {TEXT("1200.25"), 1200}, {TEXT("0"), 0}, {TEXT("0.4"), 0}, {TEXT("-5"), -1},
            {TEXT("1.2.3"), -1}, {TEXT("12a"), -1}, {TEXT("1e3"), -1}, {TEXT("."), -1}, {TEXT(" "), -1}, {TEXT(""), -1}};
        for (const auto &[Text, Want] : Cases)
            Check(TypedNumber(Text) == Want, FString::Printf(TEXT("typed \"%s\": %.0f (want %.0f)"), Text, TypedNumber(Text), Want));
    }
    /** Our material goes on the painted part of each of the game's meshes, never on a valve's window or a junction's far-off picture. */
    static void Painted()
    {
        const struct { const TCHAR *Name; const FLook *Look; TArray<int32> Want; } Cases[] = {{TEXT("Hyperjunction"), &JunctionLook, {0}}, {TEXT("HyperjunctionT"), &TJunctionLook, {0, 1}},
            {TEXT("Hyperpump"), &PumpLook, {0}}, {TEXT("Hypervalve"), &ValveLook, {1}}, {TEXT("HypervalveOverflow"), &OverflowLook, {1}}};
        for (const auto &[Name, Look, Want] : Cases)
        {
            TArray<UMeshComponent *> Meshes;
            if (UClass *Class = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Hyperpipes/Build_%s.Build_%s_C"), Name, Name)))
                UFGBlueprintFunctionLibrary::GetAllMeshComponentsInClass(Class, Meshes);
            bool bRight = false;
            for (const UMeshComponent *Each : Meshes)
                if (const auto *Mesh = Cast<UStaticMeshComponent>(Each); Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName() == Look->Mesh)
                    bRight = PaintedSlots(*Look, Mesh) == Want;
            Check(bRight, FString::Printf(TEXT("%s: our material goes on its painted part"), Name));
        }
    }
    static void Count(AHyperpipesSubsystem *Store, const TCHAR *When)
    {
        TArray<FString> Rates, Valves;
        for (TActorIterator<AFGBuildablePipeline> It(Store->GetWorld()); It; ++It)
            if (IsFlux(*It) && IsValid(*It))
                Rates.Add(FString::FromInt(Rate(*It)));
        for (TActorIterator<AFGBuildablePipelinePump> It(Store->GetWorld()); It; ++It)
            if (IsValve(*It) && IsValid(*It))
                Valves.Add(Settings(*It));
        // Ours, the blueprint's copies, and player B's last pipe.
        Check(Joined(Rates) == TEXT("1200, 1200, 30000, 30000, 30000, 6000, 6000, 6000, 6000, 7770, 7770"), FString(When) + TEXT(" pipes: ") + Joined(Rates));
        Check(Joined(Valves) == TEXT("0/-1%, 0/-1%, 15000/-1%, 15000/-1%, 9000/5%, 9000/5%, 9000/75%, 9000/75%, none, none, none, none"),
              FString(When) + TEXT(" valves: ") + Joined(Valves));
    }
    /** Asset built over Old as the build gun does it: the real hologram aimed at Old's side, then the same steps in the same order. */
    static AFGBuildable *BuildOver(AFGBuildable *Old, const FString &Asset, FString &Why)
    {
        UWorld *World = Old->GetWorld();
        FActorSpawnParameters Always;
        Always.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        UClass *Body = LoadClass<AFGCharacterPlayer>(nullptr, TEXT("/Game/FactoryGame/Character/Player/Char_Player.Char_Player_C"));
        const FTransform At = Old->GetActorTransform();
        auto *By = World->SpawnActor<AFGCharacterPlayer>(Body, At.GetLocation() + FVector(0, 0, 5000), FRotator::ZeroRotator, Always);
        AFGHologram *H = By ? AFGHologram::SpawnHologramFromRecipe(Load(TEXT("Recipe_") + Asset), By, At.GetLocation(), By) : nullptr;
        AFGBuildable *New = nullptr;
        if (H)
        {
            H->UpdateHologramPlacement(FHitResult(Old, Old->FindComponentByClass<UPrimitiveComponent>(), At.GetLocation() + FVector(0, 0, 100), FVector::ForwardVector));
            H->ValidatePlacementAndCost(By->GetInventory());
            TArray<TSubclassOf<UFGConstructDisqualifier>> Against;
            H->GetConstructDisqualifiers(Against);
            for (const TSubclassOf<UFGConstructDisqualifier> &Each : Against)
                if (!Each->GetName().Contains(TEXT("Unaffordable")) && !Each->GetName().Contains(TEXT("Initializing"))) // the test player carries nothing, and the hologram is a frame old
                    Why += Each->GetName() + TEXT(" ");
            if (H->GetUpgradedActor() == Old && Why.IsEmpty())
            {
                IFGDismantleInterface::Execute_PreUpgrade(Old);
                TArray<AActor *> Children;
                New = Cast<AFGBuildable>(H->Construct(Children, FNetConstructionID()));
                if (New)
                {
                    IFGDismantleInterface::Execute_Upgrade(Old, New);
                    IFGDismantleInterface::Execute_Dismantle(Old);
                }
            }
            else
                Why += FString::Printf(TEXT("%s aims at %s"), *H->GetClass()->GetName(), *GetNameSafe(H->GetUpgradedActor()));
            H->Destroy();
        }
        if (By)
            By->Destroy();
        return New && New->GetActorTransform().Equals(At, .1f) ? New : nullptr;
    }
    /** Each part over the game's own, and an Overflow Valve over a Hyper Valve: it keeps its pipe, the fluid in it and a valve's limit. */
    static void Swap(AHyperpipesSubsystem *Store, const FVector &At)
    {
        UWorld *World = Store->GetWorld();
        const auto Spawn = [World](UClass *Class, const FVector &Where) {
            const FTransform T(FRotator::ZeroRotator, Where);
            AFGBuildable *Out = AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, T);
            Out->FinishSpawning(T);
            return Out;
        };
        const TPair<const TCHAR *, const TCHAR *> Parts[] = {{TEXT("Hyperjunction"), nullptr}, {TEXT("HyperjunctionT"), nullptr}, {TEXT("Hypervalve"), nullptr},
                                                             {TEXT("HypervalveOverflow"), TEXT("Hypervalve")}, {TEXT("Hyperbuffer"), nullptr}, {TEXT("HyperbufferIndustrial"), nullptr}};
        int32 Spot = 0;
        for (const auto &[Asset, Over] : Parts)
        {
            UClass *Class = Load(FString(TEXT("Build_")) + Asset);
            AFGBuildable *Old = Spawn(Over ? Load(FString(TEXT("Build_")) + Over) : Class->GetSuperClass(), At + FVector(0, 5000 * Spot++, 0));
            auto *End = Old->FindComponentByClass<UFGPipeConnectionComponent>();
            AFGBuildablePipeline *Joined = Pipe(World, End->GetComponentLocation(), Player(104));
            Joined->GetPipeConnection0()->SetConnection(End);
            Cast<IFGFluidIntegrantInterface>(Old)->GetFluidBox()->Content = .5f;
            auto *OldValve = Cast<AFGBuildablePipelinePump>(Old);
            if (OldValve)
                Over ? Store->SetValve(OldValve, 300.f, -1.f) : OldValve->SetUserFlowLimit(5.f); // 300 a minute either way
            FString Why;
            AFGBuildable *New = BuildOver(Old, Asset, Why);
            const UFGPipeConnectionComponentBase *To = Joined->GetPipeConnection0()->GetConnection();
            const float Holds = New ? Cast<IFGFluidIntegrantInterface>(New)->GetFluidBox()->Content : -1.f;
            const FHyperpipesValveRecord *Set = New && OldValve ? Store->FindValve(Cast<AFGBuildablePipelinePump>(New)) : nullptr;
            const float Limit = Set ? Set->Limit * 60.f : -1.f;
            Check(New && New->GetClass() == Class && To && To->GetOwner() == New && FMath::IsNearlyEqual(Holds, .5f, .01f) && (!OldValve || FMath::IsNearlyEqual(Limit, 300.f, 1.f)),
                  FString::Printf(TEXT("%s built over %s: pipe to %s, holds %.2f of 0.50, limit %.0f %s"), Asset, *GetNameSafe(Old->GetClass()), *GetNameSafe(To ? To->GetOwner() : nullptr), Holds, Limit, *Why));
            Joined->Destroy();
            (New ? New : Old)->Destroy();
        }
    }
    static void Run(AHyperpipesSubsystem *Store)
    {
        const FPlayerInfoHandle A = Player(101), B = Player(102), C = Player(103);
        if (Store->PlayerLimits.Num())
        {
            Check(FMath::RoundToInt(Store->NewRunLimit(A) * 60.f) == 6000, TEXT("loaded: player A's last limit"));
            Check(FMath::RoundToInt(Store->NewRunLimit(B) * 60.f) == 30000, TEXT("loaded: player B's last limit"));
            Count(Store, TEXT("loaded"));
            UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST loaded"));
            return;
        }
        HyperCosts::Test(Store->GetWorld(), CostsKey, 21, [](bool bPass, const FString &What) { Check(bPass, What); });
        Typed();
        Painted();
        const auto Section = [](const TCHAR *Asset) {
            TArray<TSubclassOf<UFGCategory>> Out;
            UFGItemDescriptor::GetSubCategories(Load(FString(TEXT("Desc_")) + Asset), Out);
            return Out.Num() == 1 ? Out[0].Get() : nullptr;
        };
        UClass *Fittings = UHyperpipesFittingsSubCategory::StaticClass(), *Pipes = UHyperpipesSubCategory::StaticClass();
        const float After = UFGCategory::GetMenuPriority(Fittings) - UFGCategory::GetMenuPriority(Pipes);
        Check(Section(TEXT("HyperpipeMk1")) == Pipes && Section(TEXT("HyperpipeMk7")) == Pipes && Section(TEXT("Hyperpump")) == Fittings && Section(TEXT("Hyperbuffer")) == Fittings && After > 0.f && After < 1.f,
              TEXT("menu: pipes in Hyperpipes, the pump and buffer in the fittings section after it"));
        Swap(Store, FVector(0, 60000, 60000));
        if (const auto *Widget = FindFProperty<FSoftClassProperty>(AFGBuildable::StaticClass(), TEXT("mInteractWidgetSoftClass")))
        {
            const FString Path = Widget->GetPropertyValue_InContainer(FluxClass->GetDefaultObject()).ToString();
            Check(Path.Contains(TEXT("Widget_PipelineInspector")), TEXT("a Flux's own window: ") + Path);
        }
        UWorld *World = Store->GetWorld();
        const FVector At(0, 0, 60000);
        const auto Row = [At](int32 Number) { return At + FVector(0, 1000 * Number, 0); };
        // Two players type a limit, then each builds.
        Store->Remember(A, 6000.f);
        Store->Remember(B, 30000.f);
        AFGBuildablePipeline *ByA = Pipe(World, Row(0), A), *ByB = Pipe(World, Row(1), B), *ByC = Pipe(World, Row(2), C);
        // B builds onto A's run.
        AFGBuildablePipeline *OnA = Pipe(World, Row(0) + FVector(2000, 0, 0), B, ByA);
        AFGBuildablePipelinePump *Limited = Valve(World, ValveClass, Row(4)), *Shut = Valve(World, ValveClass, Row(5)), *Unset = Valve(World, ValveClass, Row(6));
        // 5% is the game's own value of the field that carries a threshold in a blueprint.
        AFGBuildablePipelinePump *At75 = Valve(World, OverflowClass, Row(7)), *At5 = Valve(World, OverflowClass, Row(8)), *UnsetOverflow = Valve(World, OverflowClass, Row(9));
        Store->SetValve(Limited, 15000.f, -1.f);
        Store->SetValve(Shut, 0.f, -1.f);
        Store->SetValve(At75, 9000.f, 75.f);
        Store->SetValve(At5, 9000.f, 5.f);
        Later(Store, [=] {
            Runs(ByA, 6000, TEXT("player A's new run"));
            Runs(ByB, 30000, TEXT("player B's new run"));
            Runs(ByC, 1200, TEXT("new run of a player who never typed a limit"));
            Check(OnA && JoinedFlux(OnA->GetPipeConnection0()) == ByA, TEXT("B's pipe is joined to A's"));
            Runs(OnA, 6000, TEXT("player B's pipe on A's run"));
            Check(!Store->Shown.ContainsByPredicate([ByC](const FHyperpipesRecord &Each) { return Each.Pipe == ByC; }) && Store->Shown.Num() == 3,
                  FString::Printf(TEXT("clients are sent %d pipes, not the one at the default (want 3)"), Store->Shown.Num()));
            Check(FMath::IsNearlyEqual(Limited->GetFluidBox()->FlowLimit * 60.f, 15000.f, 1.f), TEXT("a valve set to 15,000 has ticked and runs at it"));
            // One typed over the most a Flux takes is held to it; then set again, split as a junction does, and merged again.
            AFGBuildablePipeline *Set = Pipe(World, Row(3), A);
            Store->SetRunLimit(Set, 77700.f);
            Runs(Set, 60000, TEXT("typed over the most"));
            Store->SetRunLimit(Set, 7770.f);
            const TArray<AFGBuildablePipeline *> Pieces = AFGBuildablePipeline::Split(Set, 1000.f, true);
            Check(Pieces.Num() == 2, FString::Printf(TEXT("split into %d (want 2)"), Pieces.Num()));
            Later(Store, [=] {
                for (const AFGBuildablePipeline *Piece : Pieces)
                    Runs(Piece, 7770, TEXT("piece of a split pipe"));
                AFGBuildablePipeline *Whole = AFGBuildablePipeline::Merge(Pieces);
                Later(Store, [=] {
                    Runs(Whole, 7770, TEXT("merged pipe"));
                    // A blueprint of all of it, one run at exactly 1,200, the Flux class's own limit.
                    auto *Blueprints = AFGBlueprintSubsystem::Get(World);
                    FBlueprintRecord Record;
                    Record.BlueprintName = TEXT("HyperpipesSelfTest");
                    FBlueprintHeader Header = Blueprints->WriteBlueprintToArchive(Record, FTransform(At),
                                                                                  {ByA, OnA, ByB, Whole, ByC, Limited, Shut, Unset, At75, At5, UnsetOverflow}, FIntVector(4, 4, 4));
                    Blueprints->EnumerateBlueprints(); // or the game doesn't know the file it just wrote
                    UFGBlueprintDescriptor *Descriptor = Blueprints->CreateBlueprintDescriptor(Record, Header);
                    TArray<AFGBuildable *> Placed;
                    Blueprints->LoadStoredBlueprint(Descriptor, FTransform(At + FVector(0, 20000, 0)), Placed);
                    Check(Placed.Num() == 11, FString::Printf(TEXT("blueprint placed %d buildings (want 11)"), Placed.Num()));
                    AFGBuildablePipeline *Next = Pipe(World, Row(10), B);
                    TArray<TWeakObjectPtr<AFGBuildable>> Copies;
                    for (AFGBuildable *Each : Placed)
                        Copies.Add(Each);
                    Later(Store, [=] {
                        TArray<FString> Rates, Valves;
                        for (const TWeakObjectPtr<AFGBuildable> &Each : Copies)
                            if (const auto *Flux = Cast<AFGBuildablePipeline>(Each.Get()))
                                Rates.Add(FString::FromInt(Rate(Flux)));
                            else if (const auto *Pump = Cast<AFGBuildablePipelinePump>(Each.Get()))
                                Valves.Add(Settings(Pump));
                        Check(Joined(Rates) == TEXT("1200, 30000, 6000, 6000, 7770"), TEXT("blueprint pipes: ") + Joined(Rates));
                        Check(Joined(Valves) == TEXT("0/-1%, 15000/-1%, 9000/5%, 9000/75%, none, none"), TEXT("blueprint valves: ") + Joined(Valves));
                        Runs(Next, 30000, TEXT("player B's next new run"));
                        Count(Store, TEXT("before saving"));
                        UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST done"));
                    });
                });
            });
        });
    }
};
