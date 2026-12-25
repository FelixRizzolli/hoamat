#include "HoamatSaveFormat.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Hash/xxhash.h"
#include "HoamatSaveLog.h"
#include "JsonObjectConverter.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY(LogHoamatSave);

namespace
{
	/** "HSAV" and the version of the layout below. The version of the content is in the header. */
	constexpr uint32 Magic = 0x56415348;
	constexpr uint32 Layout = 1;
	constexpr uint32 MaxSize = 256 << 20;

	/** The start of the file, then come header, picture and body without gaps */
	struct FPreamble
	{
		uint32 Magic = ::Magic;
		uint32 Layout = ::Layout;
		uint32 HeaderSize = 0;
		uint32 PictureSize = 0;
		uint32 BodySize = 0;
		/** Size of the body when unpacked */
		uint32 BodyRawSize = 0;
		uint64 HeaderHash = 0;
		uint64 PictureHash = 0;
		uint64 BodyHash = 0;
		/** Of everything above */
		uint64 Hash = 0;

		uint64 Sum() const { return FXxHash64::HashBuffer(this, offsetof(FPreamble, Hash)).Hash; }
		int64 FileSize() const { return int64(sizeof(FPreamble)) + HeaderSize + PictureSize + BodySize; }
	};
	static_assert(sizeof(FPreamble) == 56, "The layout of the file must not depend on the compiler");
	static_assert(PLATFORM_LITTLE_ENDIAN, "The numbers are stored as they are in memory");

	uint64 HashOf(TConstArrayView<uint8> Bytes)
	{
		return FXxHash64::HashBuffer(Bytes.GetData(), Bytes.Num()).Hash;
	}

	TArray<uint8> ToBytes(const TSharedRef<FJsonObject>& Object)
	{
		FString Text;
		const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Object, Writer);
		const FTCHARToUTF8 Utf8(*Text, Text.Len());
		return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	}

	TSharedPtr<FJsonObject> FromBytes(TConstArrayView<uint8> Bytes)
	{
		const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		TSharedPtr<FJsonObject> Out;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Text.Length(), Text.Get())), Out);
		return Out;
	}

	EHoamatSaveResult CheckPreamble(const FPreamble& Start, int64 FileSize)
	{
		if (Start.Magic != Magic)
		{
			return EHoamatSaveResult::Damaged;
		}
		if (Start.Layout > Layout)
		{
			return EHoamatSaveResult::TooNew;
		}
		return Start.Hash == Start.Sum() && Start.FileSize() == FileSize && Start.BodyRawSize <= MaxSize
			? EHoamatSaveResult::Ok : EHoamatSaveResult::Damaged;
	}

	bool ReadHeader(TConstArrayView<uint8> Bytes, uint64 Hash, FHoamatSlotInfo& Out)
	{
		const TSharedPtr<FJsonObject> Json = HashOf(Bytes) == Hash ? FromBytes(Bytes) : nullptr;
		return Json && FJsonObjectConverter::JsonObjectToUStruct(Json.ToSharedRef(), &Out, 0, CPF_Transient);
	}
}

TSharedRef<FJsonObject> HoamatData::Load(const TCHAR* Name)
{
	const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Save") / Name;
	TArray<uint8> Bytes;
	TSharedPtr<FJsonObject> Out;
	if (FFileHelper::LoadFileToArray(Bytes, *File))
	{
		Out = FromBytes(Bytes);
	}
	if (!Out)
	{
		UE_LOG(LogHoamatSave, Error, TEXT("Cannot read %s"), *File);
		Out = MakeShared<FJsonObject>();
	}
	return Out.ToSharedRef();
}

FHoamatSaveFormat::FHoamatSaveFormat()
	: Version(CurrentVersion)
{
	// Version 1 is the first one. The next change of meaning adds its step here:
	// Steps.Add(1, [](FHoamatSlotInfo& Info, FJsonObject& Blocks) { ...; return true; });
}

bool FHoamatSaveFormat::Write(const FHoamatSaveData& Data, TArray<uint8>& Out) const
{
	FHoamatSlotInfo Info = Data.Info;
	Info.Version = Version;
	const TSharedRef<FJsonObject> InfoJson = MakeShared<FJsonObject>();
	if (!Data.Blocks || !FJsonObjectConverter::UStructToJsonObject(FHoamatSlotInfo::StaticStruct(), &Info, InfoJson, 0, CPF_Transient))
	{
		return false;
	}
	const TArray<uint8> Header = ToBytes(InfoJson);
	const TArray<uint8> Raw = ToBytes(Data.Blocks.ToSharedRef());

	int32 PackedSize = FCompression::CompressMemoryBound(NAME_Zlib, Raw.Num());
	TArray<uint8> Body;
	Body.SetNumUninitialized(PackedSize);
	if (Raw.Num() > int32(MaxSize) || !FCompression::CompressMemory(NAME_Zlib, Body.GetData(), PackedSize, Raw.GetData(), Raw.Num()))
	{
		return false;
	}
	Body.SetNum(PackedSize);

	FPreamble Start;
	Start.HeaderSize = Header.Num();
	Start.PictureSize = Data.Thumbnail.Num();
	Start.BodySize = Body.Num();
	Start.BodyRawSize = Raw.Num();
	Start.HeaderHash = HashOf(Header);
	Start.PictureHash = HashOf(Data.Thumbnail);
	Start.BodyHash = HashOf(Body);
	Start.Hash = Start.Sum();

	Out.Reset(Start.FileSize());
	Out.Append(reinterpret_cast<const uint8*>(&Start), sizeof(Start));
	Out.Append(Header);
	Out.Append(Data.Thumbnail);
	Out.Append(Body);
	return true;
}

EHoamatSaveResult FHoamatSaveFormat::Read(TConstArrayView<uint8> Bytes, FHoamatSaveData& Out) const
{
	FPreamble Start;
	if (Bytes.Num() < int32(sizeof(Start)))
	{
		return EHoamatSaveResult::Damaged;
	}
	FMemory::Memcpy(&Start, Bytes.GetData(), sizeof(Start));
	const EHoamatSaveResult Check = CheckPreamble(Start, Bytes.Num());
	if (Check != EHoamatSaveResult::Ok)
	{
		return Check;
	}
	const TConstArrayView<uint8> Header = Bytes.Slice(sizeof(Start), Start.HeaderSize);
	const TConstArrayView<uint8> Picture = Bytes.Slice(sizeof(Start) + Start.HeaderSize, Start.PictureSize);
	const TConstArrayView<uint8> Body = Bytes.Slice(sizeof(Start) + Start.HeaderSize + Start.PictureSize, Start.BodySize);

	Out = FHoamatSaveData();
	if (!ReadHeader(Header, Start.HeaderHash, Out.Info) || HashOf(Body) != Start.BodyHash)
	{
		return EHoamatSaveResult::Damaged;
	}
	if (Out.Info.Version > Version)
	{
		return EHoamatSaveResult::TooNew;
	}
	// a damaged picture is no reason to lose the game
	if (HashOf(Picture) == Start.PictureHash)
	{
		Out.Thumbnail = TArray<uint8>(Picture);
	}

	TArray<uint8> Raw;
	Raw.SetNumUninitialized(Start.BodyRawSize);
	if (!FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), Raw.Num(), Body.GetData(), Body.Num()))
	{
		return EHoamatSaveResult::Damaged;
	}
	Out.Blocks = FromBytes(Raw);
	if (!Out.Blocks)
	{
		return EHoamatSaveResult::Damaged;
	}
	while (Out.Info.Version < Version)
	{
		const FStep* Step = Steps.Find(Out.Info.Version);
		if (!Step || !(*Step)(Out.Info, *Out.Blocks))
		{
			UE_LOG(LogHoamatSave, Error, TEXT("Cannot convert a save from version %d"), Out.Info.Version);
			return EHoamatSaveResult::CannotConvert;
		}
		++Out.Info.Version;
	}
	return EHoamatSaveResult::Ok;
}

EHoamatSaveResult FHoamatSaveFormat::ReadFile(const FString& File, int32 Backups, FHoamatSaveData& Out) const
{
	EHoamatSaveResult Worst = EHoamatSaveResult::NotFound;
	for (const FString& Name : HoamatFiles::Candidates(File, Backups))
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Name, FILEREAD_Silent))
		{
			continue;
		}
		const EHoamatSaveResult Result = Read(Bytes, Out);
		if (Result == EHoamatSaveResult::Ok)
		{
			return Name == File ? EHoamatSaveResult::Ok : EHoamatSaveResult::OkFromBackup;
		}
		if (Result != EHoamatSaveResult::Damaged)
		{
			// an intact file that this version cannot use: an older backup would silently lose progress
			return Result;
		}
		UE_LOG(LogHoamatSave, Warning, TEXT("%s is damaged"), *Name);
		Worst = Result;
	}
	return Worst;
}

EHoamatSaveResult FHoamatSaveFormat::ReadInfo(const FString& File, FHoamatSlotInfo& Out, TArray<uint8>* Thumbnail) const
{
	const TUniquePtr<IFileHandle> Handle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File));
	if (!Handle)
	{
		return EHoamatSaveResult::NotFound;
	}
	FPreamble Start;
	if (!Handle->Read(reinterpret_cast<uint8*>(&Start), sizeof(Start)))
	{
		return EHoamatSaveResult::Damaged;
	}
	const EHoamatSaveResult Check = CheckPreamble(Start, Handle->Size());
	if (Check != EHoamatSaveResult::Ok)
	{
		return Check;
	}
	TArray<uint8> Header;
	Header.SetNumUninitialized(Start.HeaderSize);
	if (!Handle->Read(Header.GetData(), Header.Num()) || !ReadHeader(Header, Start.HeaderHash, Out))
	{
		return EHoamatSaveResult::Damaged;
	}
	if (Thumbnail)
	{
		Thumbnail->SetNumUninitialized(Start.PictureSize);
		if (!Handle->Read(Thumbnail->GetData(), Thumbnail->Num()) || HashOf(*Thumbnail) != Start.PictureHash)
		{
			Thumbnail->Reset();
		}
	}
	return Out.Version > Version ? EHoamatSaveResult::TooNew : EHoamatSaveResult::Ok;
}

FString HoamatFiles::BackupName(const FString& File, int32 Index)
{
	return FString::Printf(TEXT("%s.bak%d"), *File, Index);
}

TArray<FString> HoamatFiles::Candidates(const FString& File, int32 Backups)
{
	TArray<FString> Out = { File };
	if (!FPaths::FileExists(File))
	{
		Out.Add(File + TEXT(".tmp"));
	}
	for (int32 i = 1; i <= Backups; ++i)
	{
		Out.Add(BackupName(File, i));
	}
	return Out;
}

bool HoamatFiles::Write(const FString& File, const TArray<uint8>& Bytes, int32 Backups, TFunctionRef<bool(const TArray<uint8>&)> bGood)
{
	IPlatformFile& Disk = FPlatformFileManager::Get().GetPlatformFile();
	Disk.CreateDirectoryTree(*FPaths::GetPath(File));

	const FString Temporary = File + TEXT(".tmp");
	{
		const TUniquePtr<IFileHandle> Handle(Disk.OpenWrite(*Temporary));
		if (!Handle || !Handle->Write(Bytes.GetData(), Bytes.Num()) || !Handle->Flush(true))
		{
			UE_LOG(LogHoamatSave, Error, TEXT("Cannot write %s"), *Temporary);
			return false;
		}
	}
	TArray<uint8> Written;
	if (!FFileHelper::LoadFileToArray(Written, *Temporary, FILEREAD_Silent) || Written != Bytes || !bGood(Written))
	{
		UE_LOG(LogHoamatSave, Error, TEXT("%s was not written correctly"), *Temporary);
		Disk.DeleteFile(*Temporary);
		return false;
	}

	if (Disk.FileExists(*File))
	{
		TArray<uint8> Old;
		if (Backups > 0 && FFileHelper::LoadFileToArray(Old, *File, FILEREAD_Silent) && bGood(Old))
		{
			Disk.DeleteFile(*BackupName(File, Backups));
			for (int32 i = Backups - 1; i >= 1; --i)
			{
				if (Disk.FileExists(*BackupName(File, i)))
				{
					Disk.MoveFile(*BackupName(File, i + 1), *BackupName(File, i));
				}
			}
			Disk.MoveFile(*BackupName(File, 1), *File);
		}
		else
		{
			Disk.DeleteFile(*File);
		}
	}
	if (!Disk.MoveFile(*File, *Temporary))
	{
		UE_LOG(LogHoamatSave, Error, TEXT("Cannot replace %s"), *File);
		return false;
	}
	return true;
}

void HoamatFiles::Delete(const FString& File, int32 Backups)
{
	IPlatformFile& Disk = FPlatformFileManager::Get().GetPlatformFile();
	for (const FString& Name : Candidates(File, Backups))
	{
		Disk.DeleteFile(*Name);
	}
	Disk.DeleteFile(*(File + TEXT(".tmp")));
}
