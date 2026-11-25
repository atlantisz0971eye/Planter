// Fill out your copyright notice in the Description page of Project Settings.

using UnrealBuildTool;

public class Planter : ModuleRules
{
	public Planter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "UMG" });

		// WebSockets + Json: the link to the mind server. ProceduralMeshComponent: the wall. Slate: the end screen.
		PrivateDependencyModuleNames.AddRange(new string[] { "WebSockets", "Json", "ProceduralMeshComponent", "Slate", "SlateCore",
			// The generated trunk and limb meshes (ForestTrees.cpp)
			"MeshDescription", "StaticMeshDescription",
			// The rope between the keeper's hand and the door (ForestDoor.cpp)
			"CableComponent",
			// The mixer that makes every sound the game has (ForestSound.cpp)
			"AudioMixer",
			// Finding a free port for the mind server that comes with the game (ForestLink.cpp)
			"Sockets",
			// Pasting a key from the clipboard (ForestWalker.cpp, the menu)
			"ApplicationCore" });

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
