// Throwaway test: an endless fluid source and drain, and a manager that builds rigs of
// source -> Mk.2 pipe -> cross junction -> Mk.2 pipe -> drain with raised flow limits and
// logs how much fluid each actually moves.
#pragma once

#include "CoreMinimal.h"
#include "FGFluidIntegrantInterface.h"
#include "GameFramework/Actor.h"
#include "PipeFlowTestActors.generated.h"

class UFGPipeConnectionComponent;
class AFGBuildablePipelinePump;

// Pump -> flow limit (m³/s) to put back right after the pump's own Factory_Tick, as a Hyperpump subclass would.
extern TMap<TWeakObjectPtr<AFGBuildablePipelinePump>, float> GPumpLimits;
extern int64 GPumpHookCalls;
void ReapplyPumpLimit(AFGBuildablePipelinePump *Pump);

UCLASS(NotPlaceable)
class APipeFlowTestEnd : public AActor, public IFGFluidIntegrantInterface
{
    GENERATED_BODY()
  public:
    APipeFlowTestEnd();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual FFluidBox *GetFluidBox() override { return &Box; }
    virtual TArray<UFGPipeConnectionComponent *> GetPipeConnections() override { return {Pipe.Get()}; }

    // Source: refill to the brim. Drain: empty. Adds what that took to Moved (m³).
    void Step(float Dt);
    float Feed = 0.f; // source only: m³/s at most, like a machine's port (0: refill to the brim every tick)

    UPROPERTY()
    TObjectPtr<UFGPipeConnectionComponent> Pipe;
    FFluidBox Box;
    bool bSource = false;
    double Moved = 0;
};

UCLASS(NotPlaceable)
class APipeFlowTestManager : public AActor
{
    GENERATED_BODY()
  public:
    APipeFlowTestManager();
    virtual void Tick(float Dt) override;

  private:
    enum class EMiddle : uint8
    {
        None,
        Junction,
        Pump
    };
    struct FRig
    {
        FString Name;
        float Limit = 10.f;          // m³/s on the pipes
        EMiddle Middle = EMiddle::Junction;
        bool bMiddleLimit = true;    // give the junction or pump the same limit (else it keeps vanilla)
        bool bScaleVolume = false;   // grow each box's MaxContent with the limit
        float Rise = 0.f;            // m, drain above (or below) the middle
        float SourceHead = 0.f;      // m of added pressure at the source, like a machine's port
        float PumpYaw = 0.f;
        bool bAnyPorts = false;      // switch the pump's consumer/producer ports to PCT_ANY
        float Overfill = 0.f;        // with bScaleVolume: >0 keeps the overfill at this many times its vanilla m³
        bool bOverfillPipesOnly = false;
        int32 Segments = 1;
        float MiddleVolume = 0.f;    // HyperTier rigs: >0 resets the junction or pump to this many times its vanilla volume
        float FluxPerMinute = 0.f;     // HyperTier 7 (Flux) rigs: >0 sets each run to this through the mod's SetRunLimit
        int32 HyperTier = 0;         // >0: the Hyperpipes mod's own classes (this pipe tier), with no test overrides          // pipe pieces per run
        float Feed = 0.f;            // m³/s at most from the source (0: as much as the pipe takes)
        double FirstOut = -1, Steady = -1, FillBucket = 0, FillTime = 0; // s after the build: first fluid out, first second at 95% of Feed
        bool bPumpHook = false;      // re-apply the limit after the pump's own tick
        APipeFlowTestEnd *Source = nullptr;
        APipeFlowTestEnd *Sink = nullptr;
        TArray<AActor *> Parts; // pipes, then the junction or pump
        TArray<float> BaseMaxContent, BaseOverfill;
        double Sunk = 0, Sourced = 0, Bucket = 0, BucketTime = 0, Min = 1e30, Max = 0;
        bool bOk = false;
        float PreBoxLimit = 0, PreDefault = 0; // the middle's values as found, before Apply
    };
    TArray<FRig> Rigs;
    double Clock = 0, Window = 0, BuiltAt = 0;
    int32 Ticks = 0;
    bool bBuilt = false, bWarm = false;

    void Build();
    bool BuildRig(FRig &Rig, const FVector &Origin);
    void Apply(FRig &Rig);
    void Report();
};
