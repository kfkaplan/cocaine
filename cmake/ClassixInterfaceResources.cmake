# ClassixInterfaceResources patches; included in Classix execution order.
  set(classix_resource_manager_header
    "${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.h")
  file(READ "${classix_resource_manager_header}" classix_resource_manager_header_text)
  if(NOT classix_resource_manager_header_text MATCHES "_resourceBegin")
    classix_replace(
      "\t\tuint8_t* _begin;\n\t\tuint8_t* _end;"
      "\t\tuint8_t* _begin = nullptr;\n\t\tuint8_t* _end = nullptr;\n\t\tuint8_t* _resourceBegin = nullptr;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tinline uint8_t* begin() { return _begin + sizeof(uint32_t); }"
      "\t\tinline uint8_t* begin() { return _resourceBegin != nullptr ? _resourceBegin : _begin + sizeof(uint32_t); }"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tinline const uint8_t* begin() const { return _begin; }"
      "\t\tinline const uint8_t* begin() const { return _resourceBegin != nullptr ? _resourceBegin : _begin; }"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "AddResource\\(")
    classix_replace(
      "\t\tvoid LoadFileResources(const std::string& filePath);"
      "\t\tvoid LoadFileResources(const std::string& filePath);\n\t\tvoid AddResource(uint32_t handleAddress, const Common::FourCharCode& type, uint16_t identifier, const std::string& name);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "resourceForkPath")
    classix_replace(
      "\t\tstd::unordered_map<uint32_t, std::unordered_map<std::string, ResourceEntry*>> resourcesByName;"
      "\t\tstd::unordered_map<uint32_t, std::unordered_map<std::string, ResourceEntry*>> resourcesByName;\n\t\tstd::string resourceForkPath;\n\t\tstd::string storagePath;\n\t\tint16_t reference = 2;\n\t\tbool applicationResourceFile = false;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\texplicit ResourceCatalog(Common::Allocator& allocator, const std::string& filePath);"
      "\t\texplicit ResourceCatalog(Common::Allocator& allocator, const std::string& resourceForkPath, const std::string& storagePath, int16_t reference, bool applicationResourceFile);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "currentResourceFile")
    classix_replace(
      "\t\tstd::deque<ResourceCatalog> catalogs;"
      "\t\tstd::deque<ResourceCatalog> catalogs;\n\t\tint16_t currentResourceFile = 2;\n\t\tint16_t nextResourceFile = 3;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tvoid LoadFileResources(const std::string& filePath);"
      "\t\tint16_t LoadFileResources(const std::string& filePath);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tvoid AddResource(uint32_t handleAddress, const Common::FourCharCode& type, uint16_t identifier, const std::string& name);"
      "\t\tvoid AddResource(uint32_t handleAddress, const Common::FourCharCode& type, uint16_t identifier, const std::string& name);\n\t\tvoid UpdateResFile(int16_t reference);\n\t\tint16_t CurrentResourceFile() const;\n\t\tvoid UseResourceFile(int16_t reference);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "bool DetachResource\\(")
    classix_replace(
      "\t\tvoid UpdateResFile(int16_t reference);"
      "\t\tvoid UpdateResFile(int16_t reference);\n\t\tbool DetachResource(uint32_t handleAddress);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "resourceOrder")
    classix_replace( "#include <unordered_map>" "#include <unordered_map>\n#include <vector>"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tuint8_t* _resourceBegin = nullptr;"
      "\t\tuint8_t* _resourceBegin = nullptr;\n\t\tbool resourceExposed = false;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tstd::string resourceForkPath;"
      "\t\tstd::unordered_map<uint32_t, std::vector<uint16_t>> resourceOrder;\n\t\tbool open = true;\n\t\tbool dirty = false;\n\t\tstd::string resourceForkPath;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tvoid UseResourceFile(int16_t reference);"
      "\t\tvoid UseResourceFile(int16_t reference);\n\t\tbool CloseResourceFile(int16_t reference);\n\t\tsize_t CountResources(const Common::FourCharCode& type, bool currentOnly) const;\n\t\tResourceEntry* IndexedResource(const Common::FourCharCode& type, int16_t index, bool currentOnly);\n\t\tResourceEntry* CurrentResource(const Common::FourCharCode& type, uint16_t identifier);\n\t\tuint32_t ResourceHandle(ResourceEntry* entry, bool load);\n\t\tbool LoadResourceHandle(uint32_t handle);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  classix_replace(
    "bool DetachResource(uint32_t handleAddress, uint32_t* midiEnd = nullptr);"
    "bool DetachResource(uint32_t handleAddress);"
    classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  if(NOT classix_resource_manager_header_text MATCHES "ResourceMetadata\\(")
    classix_replace(
      "\t\tbool DetachResource(uint32_t handleAddress);"
      "\t\tbool DetachResource(uint32_t handleAddress);\n\t\tbool ResourceMetadata(uint32_t handleAddress, uint16_t& id, uint32_t& type, std::string& name);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "ResourceForHandle\\(")
    classix_replace(
      "\t\tbool ResourceMetadata(uint32_t handleAddress, uint16_t& id, uint32_t& type, std::string& name);"
      "\t\tbool ResourceMetadata(uint32_t handleAddress, uint16_t& id, uint32_t& type, std::string& name);\n\t\tResourceEntry* ResourceForHandle(uint32_t handleAddress);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "ResourceFileForHandle\\(")
    classix_replace(
      "\t\tResourceEntry* ResourceForHandle(uint32_t handleAddress);"
      "\t\tResourceEntry* ResourceForHandle(uint32_t handleAddress);\n\t\tint16_t ResourceFileForHandle(uint32_t handleAddress, bool markDirty = false);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "savedResourceData")
    classix_replace(
      "\t\tbool resourceExposed = false;"
      "\t\tbool resourceExposed = false;\n\t\tbool resourceSaved = false;\n\t\tbool resourceChanged = false;\n\t\tstd::vector<uint8_t> savedResourceData;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  classix_replace(
    "void UpdateResFile(int16_t reference);"
    "void UpdateResFile(int16_t reference, uint32_t onlyHandle = 0);"
    classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  classix_replace(
    "const std::string& storagePath, int16_t reference, bool applicationResourceFile);"
    "const std::string& storagePath, int16_t reference, bool applicationResourceFile, const std::vector<uint8_t>* forkBytes = nullptr);"
    classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  classix_replace(
    "int16_t LoadFileResources(const std::string& filePath);"
    "int16_t LoadFileResources(const std::string& filePath, const std::vector<uint8_t>* forkBytes = nullptr, int fileDescriptor = -1);"
    classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  if(NOT classix_resource_manager_header_text MATCHES "SetForkWriter")
    classix_replace(
      "\t\tint16_t nextResourceFile = 3;"
      "\t\tint16_t nextResourceFile = 3;\n\t\tint16_t (*forkWriter)(int, bool, const std::vector<uint8_t>&, bool&) = nullptr;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tResourceManager(Common::Allocator& allocator);"
      "\t\tResourceManager(Common::Allocator& allocator);\n\t\tvoid SetForkWriter(int16_t (*writer)(int, bool, const std::vector<uint8_t>&, bool&)) { forkWriter = writer; }"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "int resourceDescriptor = -1;")
    classix_replace(
      "\t\tbool applicationResourceFile = false;"
      "\t\tbool applicationResourceFile = false;\n\t\tint resourceDescriptor = -1;"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "ReleaseResource\\(")
    classix_replace(
      "\t\tbool DetachResource(uint32_t handleAddress);"
      "\t\tbool DetachResource(uint32_t handleAddress);\n\t\tint16_t ReleaseResource(uint32_t handleAddress);"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
    classix_replace(
      "\t\tvoid dump();"
      "\t\tvoid EnsureResourceLoaded(ResourceEntry& entry);\n\t\tvoid dump();"
      classix_resource_manager_header_text "${classix_resource_manager_header_text}")
  endif()
  file(WRITE "${classix_resource_manager_header}" "${classix_resource_manager_header_text}")
  set(classix_resource_manager_cpp
    "${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.cpp")
  file(READ "${classix_resource_manager_cpp}" classix_resource_manager_cpp_text)
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::AddResource")
    classix_replace(
      "#include <cassert>"
      "#include <cassert>\n#include <stdexcept>"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[void ResourceManager::AddResource(uint32_t handleAddress, const FourCharCode& type,
	uint16_t identifier, const std::string& name)
{
	if (catalogs.empty())
		throw std::runtime_error("AddResource requires a loaded resource catalog");
	if (handleAddress == 0)
		throw std::invalid_argument("AddResource requires a resource handle");

	Common::UInt32* handle = allocator.ToPointer<Common::UInt32>(handleAddress);
	const uint32_t dataAddress = handle->Get();
	if (dataAddress == 0)
		throw std::invalid_argument("AddResource requires a non-null resource handle");
	const auto dataDetails = allocator.GetDetails(dataAddress);
	if (!dataDetails)
		throw std::invalid_argument("AddResource handle points outside guest memory");
	const uint32_t dataOffset = allocator.GetAllocationOffset(dataAddress);
	if (dataOffset > dataDetails->Size())
		throw std::invalid_argument("AddResource handle points outside its allocation");

	ResourceEntry resource{};
	resource.id = identifier;
	resource.name = name;
	resource.attributes = 0;
	resource._begin = reinterpret_cast<uint8_t*>(handle);
	resource._resourceBegin = allocator.ToPointer<uint8_t>(dataAddress);
	resource._end = resource._resourceBegin + dataDetails->Size() - dataOffset;

	ResourceCatalog& catalog = catalogs.back();
	auto& resourcesById = catalog.resourcesById[type.code];
	auto existing = resourcesById.find(identifier);
	if (existing != resourcesById.end() && !existing->second.name.empty())
	{
		auto namesByType = catalog.resourcesByName.find(type.code);
		if (namesByType != catalog.resourcesByName.end())
		{
			auto oldName = namesByType->second.find(existing->second.name);
			if (oldName != namesByType->second.end() &&
				oldName->second == &existing->second)
				namesByType->second.erase(oldName);
		}
	}

	ResourceEntry& stored = resourcesById[identifier];
	stored = std::move(resource);
	if (!name.empty())
		catalog.resourcesByName[type.code][name] = &stored;
}

ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::UpdateResFile")
    classix_replace(
      "#include <stdexcept>"
      "#include <stdexcept>\n#include <cerrno>\n#include <cstdlib>\n#include <cstring>\n#include <fcntl.h>\n#include <limits>\n#include <vector>\n#include <sys/stat.h>\n#include <sys/xattr.h>\n#include <unistd.h>"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "ResourceCatalog::ResourceCatalog(Common::Allocator& allocator, const std::string& path)\n\t: allocator(allocator)"
      "ResourceCatalog::ResourceCatalog(Common::Allocator& allocator, const std::string& resourceForkPath, const std::string& storagePath, int16_t reference, bool applicationResourceFile)\n\t: allocator(allocator), resourceForkPath(resourceForkPath), storagePath(storagePath), reference(reference), applicationResourceFile(applicationResourceFile)"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "FileMapping mapping(path + \"/..namedfork/rsrc\");"
      "FileMapping mapping(resourceForkPath);"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "ResourceCatalog::ResourceCatalog(ResourceCatalog&& that)\n\t: allocator(that.allocator)"
      "ResourceCatalog::ResourceCatalog(ResourceCatalog&& that)\n\t: allocator(that.allocator), resourceForkPath(std::move(that.resourceForkPath)), storagePath(std::move(that.storagePath)), reference(that.reference), applicationResourceFile(that.applicationResourceFile)"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      [=[void ResourceManager::LoadFileResources(const std::string &filePath)
	{
		ResourceCatalog catalog(allocator, filePath);
		catalogs.emplace_back(std::move(catalog));
	}]=]
      [=[int16_t ResourceManager::LoadFileResources(const std::string& filePath)
	{
		const bool applicationResourceFile = catalogs.empty();
		const int16_t reference = applicationResourceFile ? 2 : nextResourceFile++;
		std::string resourceForkPath = filePath + "/..namedfork/rsrc";
		std::string storagePath = filePath;
		if (applicationResourceFile) {
			const char* sysroot = std::getenv("COCAINE_SYSROOT");
			if (sysroot == nullptr || *sysroot == '\0') {
				storagePath.clear();
			} else {
				uint64_t hash = 14695981039346656037ull;
				for (unsigned char byte : filePath)
					hash = (hash ^ byte) * 1099511628211ull;
				std::ostringstream overlayName;
				overlayName << std::hex << hash;
				storagePath = std::string(sysroot) +
					"/.cocaine/classix-resource-forks/" +
					overlayName.str() + ".rsrc";
				if (::access(storagePath.c_str(), R_OK) == 0)
					resourceForkPath = storagePath;
			}
			currentResourceFile = reference;
		}
		ResourceCatalog catalog(
			allocator, resourceForkPath, storagePath, reference,
			applicationResourceFile);
		catalogs.emplace_back(std::move(catalog));
		return reference;
	}]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "ResourceCatalog& catalog = catalogs.back();"
      [=[auto catalogIter = std::find_if(catalogs.begin(), catalogs.end(),
		[this](const ResourceCatalog& candidate) {
			return candidate.reference == currentResourceFile;
		});
	if (catalogIter == catalogs.end())
		throw std::runtime_error("AddResource has no current resource file");
	ResourceCatalog& catalog = *catalogIter;]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[void ResourceManager::UpdateResFile(int16_t reference)
	{
		auto catalogIter = std::find_if(catalogs.begin(), catalogs.end(),
			[reference](const ResourceCatalog& catalog) {
				return catalog.reference == reference;
			});
		if (catalogIter == catalogs.end())
			throw std::invalid_argument("UpdateResFile received an unknown reference");
		ResourceCatalog& catalog = *catalogIter;

		struct SerializedResource {
			uint32_t type;
			uint16_t id;
			uint8_t attributes;
			std::string name;
			const uint8_t* bytes;
			size_t size;
			uint32_t dataOffset;
		};
		std::vector<SerializedResource> resources;
		for (auto& typedResources : catalog.resourcesById) {
			for (auto& item : typedResources.second) {
				ResourceEntry& entry = item.second;
				uint8_t* begin = entry.begin();
				uint8_t* end = entry.end();
				if (end < begin)
					throw std::runtime_error("Resource has an invalid data range");
				const size_t size = static_cast<size_t>(end - begin);
				if (size > std::numeric_limits<uint32_t>::max())
					throw std::runtime_error("Resource is too large to serialize");
				resources.push_back({
					typedResources.first, item.first, entry.attributes, entry.name,
					begin, size, 0});
			}
		}
		std::sort(resources.begin(), resources.end(),
			[](const SerializedResource& left, const SerializedResource& right) {
				return left.type != right.type ? left.type < right.type :
					left.id < right.id;
			});

		auto put16 = [](std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
			bytes[offset] = static_cast<uint8_t>(value >> 8);
			bytes[offset + 1] = static_cast<uint8_t>(value);
		};
		auto put32 = [](std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
			bytes[offset] = static_cast<uint8_t>(value >> 24);
			bytes[offset + 1] = static_cast<uint8_t>(value >> 16);
			bytes[offset + 2] = static_cast<uint8_t>(value >> 8);
			bytes[offset + 3] = static_cast<uint8_t>(value);
		};
		std::vector<uint8_t> data;
		for (SerializedResource& resource : resources) {
			if (data.size() > 0x00ffffff)
				throw std::runtime_error("Resource fork data exceeds its offset limit");
			resource.dataOffset = static_cast<uint32_t>(data.size());
			const size_t start = data.size();
			data.resize(start + sizeof(uint32_t));
			put32(data, start, static_cast<uint32_t>(resource.size));
			data.insert(data.end(), resource.bytes, resource.bytes + resource.size);
		}

		std::vector<uint32_t> types;
		for (const SerializedResource& resource : resources) {
			if (types.empty() || types.back() != resource.type)
				types.push_back(resource.type);
		}
		if (types.size() > 0x10000)
			throw std::runtime_error("Resource fork has too many types");
		if (resources.size() > 0x10000)
			throw std::runtime_error("Resource fork has too many resources");
		std::vector<uint8_t> typeList(
			2 + types.size() * 8 + resources.size() * 12, 0);
		put16(typeList, 0, types.empty() ? 0xffff :
			static_cast<uint16_t>(types.size() - 1));
		std::vector<uint8_t> names;
		size_t resourceIndex = 0;
		for (size_t typeIndex = 0; typeIndex < types.size(); ++typeIndex) {
			const size_t typeOffset = 2 + typeIndex * 8;
			const size_t firstResource = resourceIndex;
			while (resourceIndex < resources.size() &&
					resources[resourceIndex].type == types[typeIndex])
				++resourceIndex;
			const size_t count = resourceIndex - firstResource;
			const size_t referenceOffset =
				2 + types.size() * 8 + firstResource * 12;
			if (referenceOffset > 0xffff || count == 0 || count > 0x10000)
				throw std::runtime_error("Resource type reference list is too large");
			put32(typeList, typeOffset, types[typeIndex]);
			put16(typeList, typeOffset + 4, static_cast<uint16_t>(count - 1));
			put16(typeList, typeOffset + 6,
				static_cast<uint16_t>(referenceOffset));
			for (size_t index = firstResource; index < resourceIndex; ++index) {
				SerializedResource& resource = resources[index];
				const size_t reference = referenceOffset +
					(index - firstResource) * 12;
				put16(typeList, reference, resource.id);
				uint16_t nameOffset = 0xffff;
				if (!resource.name.empty()) {
					if (resource.name.size() > 255 || names.size() > 0xffff)
						throw std::runtime_error("Resource name is too large");
					nameOffset = static_cast<uint16_t>(names.size());
					names.push_back(static_cast<uint8_t>(resource.name.size()));
					names.insert(names.end(), resource.name.begin(),
						resource.name.end());
				}
				put16(typeList, reference + 2, nameOffset);
				typeList[reference + 4] = resource.attributes;
				if (resource.dataOffset > 0x00ffffff)
					throw std::runtime_error("Resource data offset is too large");
				typeList[reference + 5] =
					static_cast<uint8_t>(resource.dataOffset >> 16);
				typeList[reference + 6] =
					static_cast<uint8_t>(resource.dataOffset >> 8);
				typeList[reference + 7] =
					static_cast<uint8_t>(resource.dataOffset);
			}
		}

		constexpr size_t dataOffset = 256;
		const size_t mapOffset = dataOffset + data.size();
		const size_t mapLength = 28 + typeList.size() + names.size();
		if (mapOffset > std::numeric_limits<uint32_t>::max() ||
				mapLength > std::numeric_limits<uint32_t>::max() ||
				mapOffset + mapLength > std::numeric_limits<uint32_t>::max() ||
				28 + typeList.size() > 0xffff)
			throw std::runtime_error("Serialized resource fork is too large");

		std::vector<uint8_t> fork(mapOffset + mapLength, 0);
		put32(fork, 0, static_cast<uint32_t>(dataOffset));
		put32(fork, 4, static_cast<uint32_t>(mapOffset));
		put32(fork, 8, static_cast<uint32_t>(data.size()));
		put32(fork, 12, static_cast<uint32_t>(mapLength));
		std::copy(catalog.systemData->begin(), catalog.systemData->end(),
			fork.begin() + 16);
		std::copy(catalog.applicationData->begin(),
			catalog.applicationData->end(), fork.begin() + 16 + 0x70);
		std::copy(data.begin(), data.end(), fork.begin() + dataOffset);
		std::copy_n(fork.begin(), 16, fork.begin() + mapOffset);
		put32(fork, mapOffset + 16, 0);
		put16(fork, mapOffset + 20, static_cast<uint16_t>(reference));
		put16(fork, mapOffset + 22, 0);
		put16(fork, mapOffset + 24, 28);
		put16(fork, mapOffset + 26,
			static_cast<uint16_t>(28 + typeList.size()));
		std::copy(typeList.begin(), typeList.end(),
			fork.begin() + mapOffset + 28);
		std::copy(names.begin(), names.end(),
			fork.begin() + mapOffset + 28 + typeList.size());

		if (catalog.storagePath.empty())
			throw std::runtime_error(
				"UpdateResFile has no isolated resource-fork destination");
		auto writeAll = [&fork](int fileDescriptor) {
			size_t written = 0;
			while (written < fork.size()) {
				const ssize_t result = ::write(fileDescriptor,
					fork.data() + written, fork.size() - written);
				if (result < 0 && errno == EINTR)
					continue;
				if (result <= 0)
					return false;
				written += static_cast<size_t>(result);
			}
			return true;
		};
		if (catalog.applicationResourceFile) {
			const size_t separator = catalog.storagePath.find_last_of('/');
			const std::string directory =
				catalog.storagePath.substr(0, separator);
			const size_t parentSeparator = directory.find_last_of('/');
			const std::string parentDirectory =
				directory.substr(0, parentSeparator);
			if (::mkdir(parentDirectory.c_str(), 0700) < 0 && errno != EEXIST)
				throw std::runtime_error(
					"UpdateResFile cannot create the cocaine data directory");
			if (::mkdir(directory.c_str(), 0700) < 0 && errno != EEXIST)
				throw std::runtime_error(
					"UpdateResFile cannot create the guest resource directory");
			struct stat directoryStatus {};
			if (::stat(directory.c_str(), &directoryStatus) < 0 ||
					!S_ISDIR(directoryStatus.st_mode))
				throw std::runtime_error(
					"UpdateResFile guest resource destination is not a directory");
			const std::string temporaryPath = catalog.storagePath +
				".tmp." + std::to_string(::getpid());
			const int fileDescriptor = ::open(temporaryPath.c_str(),
				O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
			if (fileDescriptor < 0)
				throw std::runtime_error(
					"UpdateResFile cannot create the guest resource overlay");
			const bool wrote = writeAll(fileDescriptor);
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);
			if (!synced || closeResult < 0 ||
					::rename(temporaryPath.c_str(),
						catalog.storagePath.c_str()) < 0) {
				::unlink(temporaryPath.c_str());
				throw std::runtime_error(
					"UpdateResFile cannot commit the guest resource overlay");
			}
		} else {
			const int fileDescriptor = ::open(catalog.storagePath.c_str(),
				O_RDWR | O_NOFOLLOW | O_CLOEXEC);
			if (fileDescriptor < 0)
				throw std::runtime_error(
					"UpdateResFile cannot open the guest resource file");
			const bool wrote = ::fsetxattr(fileDescriptor,
				"com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) == 0;
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);
			if (!synced || closeResult < 0)
				throw std::runtime_error(
					"UpdateResFile cannot commit the guest resource fork");
		}
	}

	int16_t ResourceManager::CurrentResourceFile() const
	{
		return currentResourceFile;
	}

	void ResourceManager::UseResourceFile(int16_t reference)
	{
		if (std::find_if(catalogs.begin(), catalogs.end(),
				[reference](const ResourceCatalog& catalog) {
					return catalog.reference == reference;
				}) == catalogs.end())
			throw std::invalid_argument("UseResFile received an unknown reference");
		currentResourceFile = reference;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "typeListBegin \\+ type.referenceListOffset")
    classix_replace(
      "const ResourceType& type = typeList[i];"
      "const ResourceType& type = typeList[i];\n\t\t\tresourceReference = reinterpret_cast<const ResourceReference*>(typeListBegin + type.referenceListOffset);"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    if(NOT classix_resource_manager_cpp_text MATCHES "typeListBegin \\+ type.referenceListOffset")
      message(FATAL_ERROR "Could not correct Classix resource reference offsets")
    endif()
  endif()
  classix_replace(
    "allocator.Allocate<std::array<uint8_t, 0x70>>(path + \" rsrc system data\")"
    "allocator.Allocate<std::array<uint8_t, 0x70>>(resourceForkPath + \" rsrc system data\")"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    "allocator.Allocate<std::array<uint8_t, 0x80>>(path + \" rsrc application data\")"
    "allocator.Allocate<std::array<uint8_t, 0x80>>(resourceForkPath + \" rsrc application data\")"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    [=[ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)
	{
		for (ResourceCatalog& catalog : catalogs)
		{
			if (ResourceEntry* entry = catalog.GetRawResource(type, identifier))
				return entry;
		}
		return nullptr;
	}]=]
    [=[ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)
	{
		bool searching = false;
		for (auto catalog = catalogs.rbegin(); catalog != catalogs.rend(); ++catalog)
		{
			if (!catalog->open) continue;
			if (catalog->reference == currentResourceFile) searching = true;
			if (searching)
				if (ResourceEntry* entry = catalog->GetRawResource(type, identifier))
					return entry;
		}
		return nullptr;
	}]=]
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    [=[ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, const std::string& identifier)
	{
		for (ResourceCatalog& catalog : catalogs)
		{
			if (ResourceEntry* entry = catalog.GetRawResource(type, identifier))
				return entry;
		}
		return nullptr;
	}]=]
    [=[ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, const std::string& identifier)
	{
		bool searching = false;
		for (auto catalog = catalogs.rbegin(); catalog != catalogs.rend(); ++catalog)
		{
			if (!catalog->open) continue;
			if (catalog->reference == currentResourceFile) searching = true;
			if (searching)
				if (ResourceEntry* entry = catalog->GetRawResource(type, identifier))
					return entry;
		}
		return nullptr;
	}]=]
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    [=[			const size_t separator = catalog.storagePath.find_last_of('/');
			const std::string directory =
				catalog.storagePath.substr(0, separator);
			if (::mkdir(directory.c_str(), 0700) < 0 && errno != EEXIST)]=]
    [=[			const size_t separator = catalog.storagePath.find_last_of('/');
			const std::string directory =
				catalog.storagePath.substr(0, separator);
			const size_t parentSeparator = directory.find_last_of('/');
			const std::string parentDirectory =
				directory.substr(0, parentSeparator);
			if (::mkdir(parentDirectory.c_str(), 0700) < 0 && errno != EEXIST)
				throw std::runtime_error(
					"UpdateResFile cannot create the cocaine data directory");
			if (::mkdir(directory.c_str(), 0700) < 0 && errno != EEXIST)]=]
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::DetachResource")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[bool ResourceManager::DetachResource(uint32_t handleAddress)
	{
		if (!handleAddress)
			return false;
		for (auto& catalog : catalogs)
		{
			for (auto& type : catalog.resourcesById)
			{
				for (auto& resource : type.second)
				{
					auto& entry = resource.second;
					if (allocator.ToIntPtr(&entry.handle()) != handleAddress)
						continue;
					// Keep the detached handle intact for its caller. Later lookups use a new handle.
					const auto size = entry.end() - entry.begin();
					auto* replacement = allocator.Allocate("Reopened resource", size + sizeof(uint32_t));
					std::copy(entry.begin(), entry.end(), replacement + sizeof(uint32_t));
					entry._begin = replacement;
					entry._resourceBegin = nullptr;
					entry._end = entry.begin() + size;
					entry.handle() = allocator.ToIntPtr(entry.begin());
					return true;
				}
			}
		}
		return false;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  classix_replace(
    "bool ResourceManager::DetachResource(uint32_t handleAddress, uint32_t* midiEnd)"
    "bool ResourceManager::DetachResource(uint32_t handleAddress)"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    "\t\t\t\t\tif (midiEnd && type.first == 0x4d494449)\n\t\t\t\t\t\t*midiEnd = allocator.ToIntPtr(entry.begin()) + size;\n"
    ""
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(classix_resource_manager_cpp_text MATCHES "midiEnd")
    message(FATAL_ERROR "Could not remove Classix MIDI resource-end substitution")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::IndexedResource")
    classix_replace(
      "\t\t\t\tidResourceMap[entry.id] = entry;"
      "\t\t\t\tresourceOrder[type.identifier].push_back(entry.id);\n\t\t\t\tidResourceMap[entry.id] = entry;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\tresourcesById.swap(that.resourcesById);"
      "\t\tresourcesById.swap(that.resourcesById);\n\t\tresourceOrder.swap(that.resourceOrder);\n\t\topen = that.open;\n\t\tdirty = that.dirty;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\tResourceEntry& stored = resourcesById[identifier];"
      "\tif (existing == resourcesById.end())\n\t\tcatalog.resourceOrder[type.code].push_back(identifier);\n\tcatalog.dirty = true;\n\tresource.resourceExposed = true;\n\tResourceEntry& stored = resourcesById[identifier];"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t}\n\n\tint16_t ResourceManager::CurrentResourceFile() const"
      "\t\tcatalog.dirty = false;\n\t}\n\n\tint16_t ResourceManager::CurrentResourceFile() const"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\tcatalogs.emplace_back(std::move(catalog));\n\t\treturn reference;"
      "\t\tcatalogs.emplace_back(std::move(catalog));\n\t\tcurrentResourceFile = reference;\n\t\treturn reference;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "return candidate.reference == currentResourceFile;"
      "return candidate.open && candidate.reference == currentResourceFile;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "return catalog.reference == reference;"
      "return catalog.open && catalog.reference == reference;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}" 2)
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[bool ResourceManager::CloseResourceFile(int16_t reference)
	{
		for (auto& catalog : catalogs) {
			if (!catalog.open || catalog.reference != reference) continue;
			if (catalog.dirty) UpdateResFile(reference);
			catalog.open = false;
			if (currentResourceFile == reference) {
				currentResourceFile = 0;
				for (auto next = catalogs.rbegin(); next != catalogs.rend(); ++next)
					if (next->open) { currentResourceFile = next->reference; break; }
			}
			return true;
		}
		return false;
	}

	size_t ResourceManager::CountResources(const FourCharCode& type, bool currentOnly) const
	{
		size_t count = 0;
		for (auto catalog = catalogs.rbegin(); catalog != catalogs.rend(); ++catalog) {
			if (!catalog->open || (currentOnly && catalog->reference != currentResourceFile)) continue;
			auto entries = catalog->resourceOrder.find(type.code);
			if (entries != catalog->resourceOrder.end()) count += entries->second.size();
		}
		return count;
	}

	ResourceEntry* ResourceManager::IndexedResource(const FourCharCode& type, int16_t index, bool currentOnly)
	{
		if (index <= 0) return nullptr;
		size_t remaining = static_cast<uint16_t>(index);
		for (auto catalog = catalogs.rbegin(); catalog != catalogs.rend(); ++catalog) {
			if (!catalog->open || (currentOnly && catalog->reference != currentResourceFile)) continue;
			auto entries = catalog->resourceOrder.find(type.code);
			if (entries == catalog->resourceOrder.end()) continue;
			if (remaining > entries->second.size()) {
				remaining -= entries->second.size();
				continue;
			}
			return catalog->GetRawResource(type, entries->second[remaining - 1]);
		}
		return nullptr;
	}

	ResourceEntry* ResourceManager::CurrentResource(const FourCharCode& type, uint16_t identifier)
	{
		for (auto& catalog : catalogs)
			if (catalog.open && catalog.reference == currentResourceFile)
				return catalog.GetRawResource(type, identifier);
		return nullptr;
	}

	uint32_t ResourceManager::ResourceHandle(ResourceEntry* entry, bool load)
	{
		if (!entry) return 0;
		if (load) entry->handle() = allocator.ToIntPtr(entry->begin());
		else if (!entry->resourceExposed) entry->handle() = 0;
		entry->resourceExposed = true;
		return allocator.ToIntPtr(&entry->handle());
	}

	bool ResourceManager::LoadResourceHandle(uint32_t handle)
	{
		for (auto& catalog : catalogs) if (catalog.open)
			for (auto& type : catalog.resourcesById)
				for (auto& item : type.second)
					if (allocator.ToIntPtr(&item.second.handle()) == handle) {
						ResourceHandle(&item.second, true);
						return true;
					}
		return false;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    if(NOT classix_resource_manager_cpp_text MATCHES "resourceOrder\\[type.identifier\\]")
      message(FATAL_ERROR "Could not preserve Classix resource map order")
    endif()
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "if \\(!catalog.open\\) return false;")
    classix_replace(
      "\t\t\t\t\t// Keep the detached handle intact for its caller. Later lookups use a new handle."
      "\t\t\t\t\tif (!catalog.open) return false;\n\t\t\t\t\t// Keep the detached handle intact for its caller. Later lookups use a new handle."
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  classix_replace(
    "\t\t\t\t\tentry._resourceBegin = nullptr;\n\t\t\t\t\tentry._end = entry.begin() + size;"
    "\t\t\t\t\tentry._resourceBegin = nullptr;\n\t\t\t\t\tentry.resourceExposed = false;\n\t\t\t\t\tentry._end = entry.begin() + size;"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(NOT classix_resource_manager_cpp_text MATCHES "bool ResourceManager::ResourceMetadata\\(")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[bool ResourceManager::ResourceMetadata(uint32_t handleAddress, uint16_t& id, uint32_t& type, std::string& name)
	{
		if (!handleAddress || !allocator.IsGuestMemoryAccessible(handleAddress, sizeof(Common::UInt32)))
			return false;
		for (auto& catalog : catalogs) {
			if (!catalog.open) continue;
			for (auto& typed : catalog.resourcesById)
				for (auto& resource : typed.second) {
					auto& entry = resource.second;
					if (!entry._begin || allocator.ToIntPtr(entry._begin) != handleAddress)
						continue;
					id = entry.id;
					type = typed.first;
					name = entry.name;
					return true;
				}
		}
		return false;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "bool ResourceMetadata\\(" OR
     NOT classix_resource_manager_cpp_text MATCHES "bool ResourceManager::ResourceMetadata\\(")
    message(FATAL_ERROR "Could not generate Classix ResourceMetadata declaration and definition")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ResourceForHandle\\(")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[ResourceEntry* ResourceManager::ResourceForHandle(uint32_t handleAddress)
	{
		for (auto& catalog : catalogs) if (catalog.open)
			for (auto& type : catalog.resourcesById)
				for (auto& item : type.second)
					if (item.second._begin &&
							allocator.ToIntPtr(item.second._begin) == handleAddress)
						return &item.second;
		return nullptr;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "ResourceForHandle\\(" OR
     NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ResourceForHandle\\(")
    message(FATAL_ERROR "Could not generate Classix ResourceForHandle")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ResourceFileForHandle\\(")
    classix_replace(
      "ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[int16_t ResourceManager::ResourceFileForHandle(uint32_t handleAddress, bool markDirty)
	{
		if (!handleAddress) return 0;
		for (auto& catalog : catalogs) if (catalog.open)
			for (auto& type : catalog.resourcesById)
				for (auto& item : type.second)
					if (item.second._begin &&
							allocator.ToIntPtr(item.second._begin) == handleAddress) {
						if (markDirty) {
							catalog.dirty = true;
							item.second.resourceChanged = true;
						}
						return catalog.reference;
					}
		return 0;
	}

	ResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_header_text MATCHES "ResourceFileForHandle\\(" OR
     NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ResourceFileForHandle\\(")
    message(FATAL_ERROR "Could not generate Classix ResourceFileForHandle")
  endif()
  classix_replace(
    "const std::string& storagePath, int16_t reference, bool applicationResourceFile)\n\t: allocator"
    "const std::string& storagePath, int16_t reference, bool applicationResourceFile, const std::vector<uint8_t>* forkBytes)\n\t: allocator"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    "FileMapping mapping(resourceForkPath);\n\t\tconst uint8_t* rsrc = reinterpret_cast<const uint8_t*>(mapping.begin());"
    "std::unique_ptr<FileMapping> mapping;\n\t\tif (!forkBytes) mapping = std::make_unique<FileMapping>(resourceForkPath);\n\t\tconst uint8_t* rsrc = forkBytes ? forkBytes->data() : reinterpret_cast<const uint8_t*>(mapping->begin());"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    "int16_t ResourceManager::LoadFileResources(const std::string& filePath)"
    "int16_t ResourceManager::LoadFileResources(const std::string& filePath, const std::vector<uint8_t>* forkBytes, int fileDescriptor)"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    "allocator, resourceForkPath, storagePath, reference,\n\t\t\tapplicationResourceFile);"
    "allocator, resourceForkPath, storagePath, reference,\n\t\t\tapplicationResourceFile, resourceForkPath == filePath + \"/..namedfork/rsrc\" ? forkBytes : nullptr);"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(NOT classix_resource_manager_cpp_text MATCHES "catalog.resourceDescriptor = ::fcntl")
    classix_replace(
      "\t\tcatalogs.emplace_back(std::move(catalog));"
      "\t\tif (fileDescriptor >= 0 && !applicationResourceFile) {\n\t\t\tcatalog.resourceDescriptor = ::fcntl(fileDescriptor, F_DUPFD_CLOEXEC, 0);\n\t\t\tif (catalog.resourceDescriptor < 0) throw std::runtime_error(\"Cannot retain resource file descriptor\");\n\t\t}\n\t\tcatalogs.emplace_back(std::move(catalog));"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\tthat.systemData = nullptr;"
      "\t\tresourceDescriptor = that.resourceDescriptor;\n\t\tthat.resourceDescriptor = -1;\n\t\tthat.systemData = nullptr;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\tResourceCatalog::~ResourceCatalog()\n\t{\n"
      "\tResourceCatalog::~ResourceCatalog()\n\t{\n\t\tif (resourceDescriptor >= 0) ::close(resourceDescriptor);\n"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "const int fileDescriptor = ::open(catalog.storagePath.c_str(),\n\t\t\t\tO_RDWR | O_NOFOLLOW | O_CLOEXEC);"
      "const int fileDescriptor = catalog.resourceDescriptor >= 0 ?\n\t\t\t\t::fcntl(catalog.resourceDescriptor, F_DUPFD_CLOEXEC, 0) :\n\t\t\t\t::open(catalog.storagePath.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  classix_replace(
    [=[			const bool wrote = writeAll(fileDescriptor);
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);]=]
    [=[			struct CloseOnError {
				int fd;
				~CloseOnError() { if (fd >= 0) ::close(fd); }
			} closer{fileDescriptor};
			bool configured = false;
			const int16_t writeError = forkWriter ?
				forkWriter(fileDescriptor, false, fork, configured) : 0;
			if (writeError)
				std::fprintf(stderr, "Classix: resource overlay update failed: %d\n", writeError);
			const bool wrote = configured ? writeError == 0 : writeAll(fileDescriptor);
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);
			closer.fd = -1;]=]
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace(
    [=[			const bool wrote = ::fsetxattr(fileDescriptor,
				"com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) == 0;
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);]=]
    [=[			struct CloseOnError {
				int fd;
				~CloseOnError() { if (fd >= 0) ::close(fd); }
			} closer{fileDescriptor};
			bool configured = false;
			const int16_t writeError = forkWriter ?
				forkWriter(fileDescriptor, true, fork, configured) : 0;
			if (writeError)
				std::fprintf(stderr, "Classix: resource fork update failed: %d\n", writeError);
			const bool wrote = configured ? writeError == 0 :
				::fsetxattr(fileDescriptor, "com.apple.ResourceFork",
					fork.data(), fork.size(), 0, 0) == 0;
			const bool synced = wrote && ::fsync(fileDescriptor) == 0;
			const int closeResult = ::close(fileDescriptor);
			closer.fd = -1;]=]
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(NOT classix_resource_manager_cpp_text MATCHES "#include <memory>")
    classix_replace( "#include <sstream>" "#include <sstream>\n#include <memory>"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "#include <cstdio>")
    classix_replace( "#include <sstream>" "#include <sstream>\n#include <cstdio>"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "savedResourceData")
    classix_replace(
      "\t\t\t\tstd::copy(dataLocation, dataLocation + dataLength, entry.begin());"
      "\t\t\t\tstd::copy(dataLocation, dataLocation + dataLength, entry.begin());\n\t\t\t\tentry.savedResourceData.assign(dataLocation, dataLocation + dataLength);\n\t\t\t\tentry.resourceSaved = true;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\tresource.resourceExposed = true;\n\tResourceEntry& stored"
      "\tresource.resourceExposed = true;\n\tresource.resourceChanged = true;\n\tResourceEntry& stored"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "void ResourceManager::UpdateResFile(int16_t reference)"
      "void ResourceManager::UpdateResFile(int16_t reference, uint32_t onlyHandle)"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      [=[				uint8_t* begin = entry.begin();
				uint8_t* end = entry.end();
				if (end < begin)
					throw std::runtime_error("Resource has an invalid data range");
				const size_t size = static_cast<size_t>(end - begin);]=]
      [=[				const bool selected = !onlyHandle ||
					allocator.ToIntPtr(entry._begin) == onlyHandle;
				if (!selected && !entry.resourceSaved) continue;
				uint8_t* currentBegin = entry.begin();
				uint8_t* currentEnd = entry.end();
				if (currentEnd < currentBegin)
					throw std::runtime_error("Resource has an invalid data range");
				const uint8_t* begin = selected || entry.savedResourceData.empty() ?
					currentBegin : entry.savedResourceData.data();
				const size_t size = selected ? static_cast<size_t>(currentEnd - currentBegin) :
					entry.savedResourceData.size();]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\tcatalog.dirty = false;\n\t}\n\n\tint16_t ResourceManager::CurrentResourceFile() const"
      [=[		catalog.dirty = false;
		for (auto& type : catalog.resourcesById)
			for (auto& item : type.second) {
				auto& entry = item.second;
				if (!onlyHandle || allocator.ToIntPtr(entry._begin) == onlyHandle) {
					entry.savedResourceData.assign(entry.begin(), entry.end());
					entry.resourceSaved = true;
					entry.resourceChanged = false;
				}
				catalog.dirty = catalog.dirty || entry.resourceChanged;
			}
	}

	int16_t ResourceManager::CurrentResourceFile() const]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "entry.savedResourceData.assign" OR
     NOT classix_resource_manager_cpp_text MATCHES "if \\(!selected && !entry.resourceSaved\\) continue;" OR
     NOT classix_resource_manager_cpp_text MATCHES "resource.resourceChanged = true;")
    message(FATAL_ERROR "Could not generate selective Classix resource writes")
  endif()
  classix_replace( "allocator.Allocate(allocationName.str(), dataLength + 4)"
    "allocator.AllocateClassicHeap(allocationName.str(), dataLength + 4)"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  classix_replace( "allocator.Allocate(\"Reopened resource\", size + sizeof(uint32_t))"
    "allocator.AllocateClassicHeap(\"Reopened resource\", size + sizeof(uint32_t))"
    classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  if(NOT classix_resource_manager_cpp_text MATCHES "AllocateClassicHeap\\(allocationName.str\\(\\), dataLength \\+ 4\\)")
    message(FATAL_ERROR "Could not place Classix resources in the guest heap")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ReleaseResource")
    classix_replace(
      "\tResourceEntry* ResourceCatalog::GetRawResource(const FourCharCode& type, uint16_t identifier)"
      [=[	void ResourceCatalog::EnsureResourceLoaded(ResourceEntry& entry)
	{
		if (entry._begin) return;
		auto* block = allocator.AllocateClassicHeap("Reloaded resource",
			entry.savedResourceData.size() + sizeof(uint32_t));
		entry._begin = block;
		entry._resourceBegin = block + sizeof(uint32_t);
		entry._end = entry._resourceBegin + entry.savedResourceData.size();
		std::copy(entry.savedResourceData.begin(), entry.savedResourceData.end(), entry._resourceBegin);
		entry.handle() = allocator.ToIntPtr(entry._resourceBegin);
		entry.resourceExposed = false;
	}

	ResourceEntry* ResourceCatalog::GetRawResource(const FourCharCode& type, uint16_t identifier)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\t\t\treturn &iter->second;"
      "\t\t\t\tEnsureResourceLoaded(iter->second);\n\t\t\t\treturn &iter->second;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\t\t\t\treturn iter->second;"
      "\t\t\t\tEnsureResourceLoaded(*iter->second);\n\t\t\t\treturn iter->second;"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "\tbool ResourceManager::DetachResource(uint32_t handleAddress)"
      [=[	int16_t ResourceManager::ReleaseResource(uint32_t handleAddress)
	{
		auto* entry = ResourceForHandle(handleAddress);
		if (!entry) return -192;
		if (!entry->resourceSaved || entry->resourceChanged || (entry->attributes & 2))
			return -198;
		const auto master = allocator.GetDetails(handleAddress);
		auto data = allocator.GetDetails(entry->begin());
		if (entry->begin() == entry->_end && entry->begin() == entry->_begin + sizeof(uint32_t))
			data = master;
		if (!master || allocator.GetAllocationOffset(handleAddress) != 0 ||
				(data != master && (!data || allocator.GetAllocationOffset(entry->begin()) != 0)))
			return -198;
		// Unmarked in-memory edits are discarded; only committed bytes reload.
		if (data != master) allocator.Deallocate(entry->begin());
		allocator.Deallocate(entry->_begin);
		entry->_begin = nullptr;
		entry->_resourceBegin = entry->savedResourceData.data();
		entry->_end = entry->_resourceBegin + entry->savedResourceData.size();
		entry->resourceExposed = false;
		return 0;
	}

	bool ResourceManager::DetachResource(uint32_t handleAddress)]=]
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "if (allocator.ToIntPtr(&entry.handle()) != handleAddress)"
      "if (!entry._begin || allocator.ToIntPtr(entry._begin) != handleAddress)"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "if (allocator.ToIntPtr(&item.second.handle()) == handle)"
      "if (item.second._begin && allocator.ToIntPtr(item.second._begin) == handle)"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
    classix_replace(
      "if (!onlyHandle || allocator.ToIntPtr(entry._begin) == onlyHandle) {\n\t\t\t\t\tentry.savedResourceData.assign"
      "if (entry._begin && (!onlyHandle || allocator.ToIntPtr(entry._begin) == onlyHandle)) {\n\t\t\t\t\tentry.savedResourceData.assign"
      classix_resource_manager_cpp_text "${classix_resource_manager_cpp_text}")
  endif()
  if(NOT classix_resource_manager_cpp_text MATCHES "ResourceManager::ReleaseResource" OR
     NOT classix_resource_manager_cpp_text MATCHES "EnsureResourceLoaded\\(\\*iter->second\\)")
    message(FATAL_ERROR "Could not implement Classix resource release/reload")
  endif()
  file(WRITE "${classix_resource_manager_cpp}" "${classix_resource_manager_cpp_text}")
  set(classix_resources_cpp "${classix_compat_dir}/InterfaceLib/Resources.cpp")
  file(READ ${classix_resources_cpp} classix_resources_text)
  classix_replace( "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\"\nvoid ClassixHCreateResourceFork(InterfaceLib::Globals*, MachineState*);\nint16_t ClassixFSpCreateResourceFork(InterfaceLib::Globals*, MachineState*);\nint16_t ClassixFSpOpenResourceFork(InterfaceLib::Globals*, MachineState*, int16_t&);\nvoid ClassixHOpenResourceFork(InterfaceLib::Globals*, MachineState*);"
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "#include <cstring>")
    classix_replace(
      "#include \"NotImplementedException.h\""
      "#include \"NotImplementedException.h\"\n#include <algorithm>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <stdexcept>"
      classix_resources_text "${classix_resources_text}")
  endif()
  classix_replace( "#include \"kernel/classix_sound.h\"\n" ""
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "classixResourceError")
    classix_replace( "#include <cstring>"
      "#include <cstring>\nnamespace { int16_t classixResourceError = 0; bool classixResLoad = true; }"
      classix_resources_text "${classix_resources_text}")
  endif()
  classix_replace(
    "namespace { int16_t classixResourceError = 0; }"
    "namespace { int16_t classixResourceError = 0; bool classixResLoad = true; }"
    classix_resources_text "${classix_resources_text}")
  foreach(classix_count_api IN ITEMS CountResources Count1Resources)
    if(classix_count_api STREQUAL "Count1Resources")
      set(classix_current_only "true")
    else()
      set(classix_current_only "false")
    endif()
    classix_replace(
      "void InterfaceLib_${classix_count_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_count_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tconst size_t count = globals->resources().CountResources(Common::FourCharCode(state->r3), ${classix_current_only});\n\tstate->r3 = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(count)));\n\tclassixResourceError = 0;\n}"
      classix_resources_text "${classix_resources_text}")
  endforeach()
  foreach(classix_index_api IN ITEMS GetIndResource Get1IndResource)
    if(classix_index_api STREQUAL "Get1IndResource")
      set(classix_current_only "true")
    else()
      set(classix_current_only "false")
    endif()
    classix_replace(
      "void InterfaceLib_${classix_index_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_index_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tauto* entry = globals->resources().IndexedResource(Common::FourCharCode(state->r3), static_cast<int16_t>(state->r4), ${classix_current_only});\n\tstate->r3 = globals->resources().ResourceHandle(entry, classixResLoad);\n\tclassixResourceError = entry ? 0 : -192;\n}"
      classix_resources_text "${classix_resources_text}")
  endforeach()
  foreach(classix_resource_api IN ITEMS CountResources Count1Resources GetIndResource Get1IndResource)
    if(classix_resources_text MATCHES "void InterfaceLib_${classix_resource_api}\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tthrow PPCVM::NotImplementedException")
      message(FATAL_ERROR "Could not implement Classix ${classix_resource_api}")
    endif()
  endforeach()
  classix_replace(
    "void InterfaceLib_AddResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_AddResource(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = 0;
	const auto writable = globals->resourceFileWritable.find(
		globals->resources().CurrentResourceFile());
	if (writable != globals->resourceFileWritable.end() && !writable->second) {
		classixResourceError = -61;
		return;
	}
	if (state->r3 == 0)
		throw std::invalid_argument("AddResource requires a resource handle");

	std::string name;
	if (state->r6 != 0)
		name = InterfaceLib::PascalStringToCPPString(
			globals->allocator.ToPointer<const char>(state->r6));
	globals->resources().AddResource(
		state->r3, Common::FourCharCode(state->r4),
		static_cast<uint16_t>(state->r5), name);
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_GetResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetResource(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t type = state->r3;
	const uint32_t short_type = type >> 8;
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	const bool traceResource = (!trace || std::strcmp(trace, "0") != 0) &&
			(short_type == 0x736e64 || short_type == 0x534e44 ||
			 type == 0x4d494449 || type == 0x494e5354 ||
			 type == 0x4d445256 || type == 0x534d4f44 ||
			 type == 0x534f4e47);
	auto* resource = globals->resources().GetRawResource(
		Common::FourCharCode(type), static_cast<uint16_t>(state->r4));
	const uint32_t handle = globals->resources().ResourceHandle(resource, classixResLoad);
	if (traceResource)
		std::fprintf(stderr,
			"Classix Sound: GetResource type=0x%08x id=%d found=%d handle=0x%08x "
			"data=0x%08x bytes=%zu\n",
			type, static_cast<int16_t>(state->r4), resource != nullptr, handle,
			resource ? static_cast<uint32_t>(resource->handle()) : 0,
			resource ? static_cast<size_t>(resource->end() - resource->begin()) : 0);
	state->r3 = handle;
	classixResourceError = resource ? 0 : -192;
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    [=[	if (resource && type == 0x4d494449)
		classix_music_resource_loaded(globals, static_cast<uint16_t>(state->r4),
			resource->begin(), static_cast<size_t>(resource->end() - resource->begin()));
]=]
    "" classix_resources_text "${classix_resources_text}")
  classix_replace(
    "\tif (resource && type == 0x4d494449)\n\t\tclassix_music_resource_loaded(globals, static_cast<uint16_t>(state->r4), resource->begin(), static_cast<size_t>(resource->end() - resource->begin()));\n"
    "" classix_resources_text "${classix_resources_text}")
  if(classix_resources_text MATCHES "classix_music_resource_loaded")
    message(FATAL_ERROR "Could not remove Classix MIDI resource autoplay")
  endif()
  classix_replace(
    "void InterfaceLib_Get1Resource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_Get1Resource(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* resource = globals->resources().CurrentResource(
		Common::FourCharCode(state->r3), static_cast<uint16_t>(state->r4));
	state->r3 = globals->resources().ResourceHandle(resource, classixResLoad);
	classixResourceError = resource ? 0 : -192;
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_CurResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CurResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = static_cast<uint32_t>(
		globals->resources().CurrentResourceFile());
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_HCreateResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HCreateResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixHCreateResourceFork(globals, state);
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace( "void ClassixHCreateResourceFork(InterfaceLib::Globals*, MachineState*);"
    "int16_t ClassixHCreateResourceFork(InterfaceLib::Globals*, MachineState*);"
    classix_resources_text "${classix_resources_text}")
  classix_replace( "\tClassixHCreateResourceFork(globals, state);"
    "\tclassixResourceError = ClassixHCreateResourceFork(globals, state);"
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_FSpCreateResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FSpCreateResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = ClassixFSpCreateResourceFork(globals, state);
}]=]
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "classixResourceError = ClassixFSpCreateResourceFork")
    message(FATAL_ERROR "Could not patch Classix FSpCreateResFile")
  endif()
  classix_replace(
    "void InterfaceLib_FSpOpenResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FSpOpenResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = 0;
	const int16_t reference = ClassixFSpOpenResourceFork(globals, state, classixResourceError);
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
}]=]
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "ClassixFSpOpenResourceFork\\(globals, state, classixResourceError\\)")
    message(FATAL_ERROR "Could not patch Classix FSpOpenResFile")
  endif()
  classix_replace(
    "void InterfaceLib_OpenResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_OpenResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	auto spec = globals->allocator.AllocateAuto("OpenResFile specification", 70);
	MachineState make = *state;
	make.r3 = 0;
	make.r4 = 0;
	make.r5 = state->r3;
	make.r6 = globals->allocator.ToIntPtr(spec.ToPointer<void>());
	InterfaceLib_FSMakeFSSpec(globals, &make);
	classixResourceError = static_cast<int16_t>(make.r3);
	if (classixResourceError) {
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	MachineState open = *state;
	open.r3 = make.r6;
	open.r4 = 0;
	const int16_t reference = ClassixFSpOpenResourceFork(globals, &open, classixResourceError);
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
}]=]
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "OpenResFile specification")
    message(FATAL_ERROR "Could not patch Classix OpenResFile")
  endif()
  classix_replace(
    "void InterfaceLib_HOpenResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HOpenResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	auto spec = globals->allocator.AllocateAuto("HOpenResFile specification", 70);
	MachineState make = *state;
	make.r5 = state->r5;
	make.r6 = globals->allocator.ToIntPtr(spec.ToPointer<void>());
	InterfaceLib_FSMakeFSSpec(globals, &make);
	classixResourceError = static_cast<int16_t>(make.r3);
	if (classixResourceError) {
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	MachineState open = *state;
	open.r3 = make.r6;
	open.r4 = state->r6;
	const int16_t reference = ClassixFSpOpenResourceFork(globals, &open, classixResourceError);
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(reference));
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_SetResLoad(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetResLoad(InterfaceLib::Globals*, MachineState* state)
{
	classixResLoad = static_cast<uint8_t>(state->r3) != 0;
	classixResourceError = 0;
}]=]
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "void InterfaceLib_LoadResource\\(")
    classix_append_once(classix_resources_text "${classix_resources_text}" [=[
void InterfaceLib_LoadResource(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = globals->resources().LoadResourceHandle(state->r3) ? 0 : -192;
}
]=])
  endif()
  classix_replace(
    "void InterfaceLib_CloseResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CloseResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t reference = static_cast<int16_t>(state->r3);
	try {
		if (reference == 0) { classixResourceError = 0; return; }
		if (!globals->resources().CloseResourceFile(reference)) {
			classixResourceError = -193;
			return;
		}
		auto& files = globals->classixOpenFiles;
		files.erase(std::remove_if(files.begin(), files.end(), [reference](const auto& file) {
			return file.reference == reference;
		}), files.end());
		globals->resourceFileWritable.erase(reference);
		classixResourceError = 0;
	} catch (const std::exception&) {
		classixResourceError = -36;
	}
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_UseResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_UseResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	try {
		globals->resources().UseResourceFile(static_cast<int16_t>(state->r3));
		classixResourceError = 0;
	} catch (const std::invalid_argument&) {
		classixResourceError = -193;
	}
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_DetachResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DetachResource(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!globals->resources().DetachResource(state->r3)) {
		classixResourceError = -192;
		return;
	}
	ClassixSetHandleResourceBit(globals, state->r3, false);
	classixResourceError = 0;
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_GetResInfo(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetResInfo(InterfaceLib::Globals* globals, MachineState* state)
{
	uint16_t id;
	uint32_t type;
	std::string name;
	if (!globals->resources().ResourceMetadata(state->r3, id, type, name)) {
		classixResourceError = -192;
		return;
	}
	const size_t length = std::min<size_t>(255, name.size());
	auto& allocator = globals->allocator;
	if (!state->r4 || !state->r5 || !state->r6 ||
			!allocator.IsGuestMemoryAccessible(state->r4, 2) ||
			!allocator.IsGuestMemoryAccessible(state->r5, 4) ||
			!allocator.IsGuestMemoryAccessible(state->r6, length + 1)) {
		classixResourceError = -50;
		return;
	}
	const uint8_t idBytes[] = {static_cast<uint8_t>(id >> 8), static_cast<uint8_t>(id)};
	const uint8_t typeBytes[] = {
		static_cast<uint8_t>(type >> 24), static_cast<uint8_t>(type >> 16),
		static_cast<uint8_t>(type >> 8), static_cast<uint8_t>(type)};
	uint8_t pascalName[256];
	pascalName[0] = static_cast<uint8_t>(length);
	std::memcpy(pascalName + 1, name.data(), length);
	classixResourceError =
		allocator.WriteGuestMemory(state->r4, idBytes, sizeof idBytes) &&
		allocator.WriteGuestMemory(state->r5, typeBytes, sizeof typeBytes) &&
		allocator.WriteGuestMemory(state->r6, pascalName, length + 1) ? 0 : -50;
}]=]
    classix_resources_text "${classix_resources_text}")
  if(NOT classix_resources_text MATCHES "ResourceMetadata\\(state->r3, id, type, name\\)")
    message(FATAL_ERROR "Could not implement Classix GetResInfo")
  endif()
  classix_replace(
    "void InterfaceLib_ReleaseResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ReleaseResource(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = globals->resources().ReleaseResource(state->r3);
	if (classixResourceError == 0) globals->handleStates.erase(state->r3);
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_ReadPartialResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ReadPartialResource(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = 0;
	if (state->r3 == 0)
		throw std::invalid_argument("ReadPartialResource requires a resource handle");

	const int32_t offset = static_cast<int32_t>(state->r4);
	const int32_t count = static_cast<int32_t>(state->r6);
	if (offset < 0 || count < 0)
		throw std::invalid_argument("ReadPartialResource received a negative range");

	const auto handleDetails = globals->allocator.GetDetails(state->r3);
	if (!handleDetails)
		throw std::invalid_argument("ReadPartialResource received an invalid handle");
	const size_t handleOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (handleOffset > handleDetails->Size() ||
			sizeof(Common::UInt32) > handleDetails->Size() - handleOffset)
		throw std::out_of_range("ReadPartialResource handle is truncated");

	const uint32_t dataAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto dataDetails = globals->allocator.GetDetails(dataAddress);
	if (!dataAddress || !dataDetails)
		throw std::invalid_argument("ReadPartialResource has an invalid data handle");
	const size_t dataOffset =
		globals->allocator.GetAllocationOffset(dataAddress);
	if (dataOffset > dataDetails->Size())
		throw std::out_of_range("ReadPartialResource data pointer is out of bounds");
	const size_t dataSize = dataDetails->Size() - dataOffset;
	const size_t requestedOffset = static_cast<size_t>(offset);
	const size_t requestedCount = static_cast<size_t>(count);
	if (requestedOffset > dataSize)
	{
		classixResourceError = -50;
		return;
	}
	const size_t available = dataSize - requestedOffset;
	const size_t bytesToCopy =
		requestedCount < available ? requestedCount : available;
	if (bytesToCopy != requestedCount)
		classixResourceError = -50;
	if (bytesToCopy == 0)
		return;

	if (state->r5 == 0)
		throw std::invalid_argument("ReadPartialResource requires an output buffer");
	const auto bufferDetails = globals->allocator.GetDetails(state->r5);
	if (!bufferDetails)
		throw std::invalid_argument("ReadPartialResource received an invalid output buffer");
	const size_t bufferOffset =
		globals->allocator.GetAllocationOffset(state->r5);
	if (bufferOffset > bufferDetails->Size() ||
			bytesToCopy > bufferDetails->Size() - bufferOffset)
		throw std::out_of_range("ReadPartialResource output buffer is too small");

	const uint32_t sourceAddress =
		dataAddress + static_cast<uint32_t>(requestedOffset);
	std::memmove(globals->allocator.ToPointer<uint8_t>(state->r5),
		globals->allocator.ToPointer<const uint8_t>(sourceAddress),
		bytesToCopy);
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    [=[	const size_t requestedOffset = static_cast<size_t>(offset);
	const size_t requestedCount = static_cast<size_t>(count);
	if (requestedOffset > dataSize ||
			requestedCount > dataSize - requestedOffset)
		throw std::out_of_range("ReadPartialResource range exceeds the resource");
	if (requestedCount == 0)
		return;]=]
    [=[	const size_t requestedOffset = static_cast<size_t>(offset);
	const size_t requestedCount = static_cast<size_t>(count);
	if (requestedOffset > dataSize)
	{
		classixResourceError = -50;
		return;
	}
	const size_t available = dataSize - requestedOffset;
	const size_t bytesToCopy =
		requestedCount < available ? requestedCount : available;
	if (bytesToCopy != requestedCount)
		classixResourceError = -50;
	if (bytesToCopy == 0)
		return;]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    [=[	const uint32_t dataAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto dataDetails = globals->allocator.GetDetails(dataAddress);]=]
    [=[	uint32_t dataAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (!dataAddress) {
		auto* resource = globals->resources().ResourceForHandle(state->r3);
		if (resource)
			dataAddress = globals->allocator.ToIntPtr(resource->begin());
	}
	const auto dataDetails = globals->allocator.GetDetails(dataAddress);]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "throw std::invalid_argument(\"ReadPartialResource has an invalid data handle: handle=\" + std::to_string(state->r3) + \" data=\" + std::to_string(dataAddress) + \" offset=\" + std::to_string(offset) + \" count=\" + std::to_string(count));"
    "throw std::invalid_argument(\"ReadPartialResource has an invalid data handle\");"
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_ReadPartialResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tif (state->r3 == 0)"
    "void InterfaceLib_ReadPartialResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassixResourceError = 0;\n\tif (state->r3 == 0)"
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    [=[	const size_t bufferOffset =
		globals->allocator.GetAllocationOffset(state->r5);
	if (bufferOffset > bufferDetails->Size() ||
			requestedCount > bufferDetails->Size() - bufferOffset)
		throw std::out_of_range("ReadPartialResource output buffer is too small");]=]
    [=[	const size_t bufferOffset =
		globals->allocator.GetAllocationOffset(state->r5);
	if (bufferOffset > bufferDetails->Size() ||
			bytesToCopy > bufferDetails->Size() - bufferOffset)
		throw std::out_of_range("ReadPartialResource output buffer is too small");]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    [=[	std::memmove(globals->allocator.ToPointer<uint8_t>(state->r5),
		globals->allocator.ToPointer<const uint8_t>(sourceAddress),
		requestedCount);]=]
    [=[	std::memmove(globals->allocator.ToPointer<uint8_t>(state->r5),
		globals->allocator.ToPointer<const uint8_t>(sourceAddress),
		bytesToCopy);]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_ResError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ResError(InterfaceLib::Globals*, MachineState* state)
{
	state->r3 = static_cast<uint32_t>(
		static_cast<int32_t>(classixResourceError));
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_UpdateResFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_UpdateResFile(InterfaceLib::Globals* globals, MachineState* state)
{
	classixResourceError = 0;
	const auto writable = globals->resourceFileWritable.find(static_cast<int16_t>(state->r3));
	if (writable != globals->resourceFileWritable.end() && !writable->second) {
		classixResourceError = -61;
		return;
	}
	globals->resources().UpdateResFile(static_cast<int16_t>(state->r3));
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_ChangedResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ChangedResource(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t reference = globals->resources().ResourceFileForHandle(state->r3);
	if (!reference) { classixResourceError = -192; return; }
	const auto writable = globals->resourceFileWritable.find(reference);
	if (writable != globals->resourceFileWritable.end() && !writable->second) {
		classixResourceError = -61;
		return;
	}
	globals->resources().ResourceFileForHandle(state->r3, true);
	classixResourceError = 0;
}]=]
    classix_resources_text "${classix_resources_text}")
  classix_replace(
    "void InterfaceLib_WriteResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_WriteResource(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t reference = globals->resources().ResourceFileForHandle(state->r3);
	if (!reference) { classixResourceError = -192; return; }
	const auto writable = globals->resourceFileWritable.find(reference);
	if (writable != globals->resourceFileWritable.end() && !writable->second) {
		classixResourceError = -61;
		return;
	}
	try {
		globals->resources().ResourceFileForHandle(state->r3, true);
		globals->resources().UpdateResFile(reference, state->r3);
		classixResourceError = 0;
	} catch (const std::runtime_error& error) {
		std::fprintf(stderr, "Classix WriteResource failed: %s\n", error.what());
		classixResourceError = -36;
	}
}]=]
    classix_resources_text "${classix_resources_text}")
  foreach(classix_resource_api IN ITEMS ChangedResource WriteResource)
    if(classix_resources_text MATCHES "void InterfaceLib_${classix_resource_api}\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tthrow PPCVM::NotImplementedException")
      message(FATAL_ERROR "Could not implement Classix ${classix_resource_api}")
    endif()
  endforeach()
  file(WRITE ${classix_resources_cpp} "${classix_resources_text}")
  set(classix_textutils_cpp "${classix_compat_dir}/InterfaceLib/TextUtils.cpp")
  file(READ ${classix_textutils_cpp} classix_textutils_text)
  classix_replace(
    "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include \"InterfaceLib.h\"\n#include <cstring>\n#include <stdexcept>\nvoid classix_munger(InterfaceLib::Globals*, PPCVM::MachineState*);"
    classix_textutils_text "${classix_textutils_text}")
  classix_replace(
    "void InterfaceLib_Munger(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_Munger(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_munger(globals, state);\n}"
    classix_textutils_text "${classix_textutils_text}")
  if(NOT classix_textutils_text MATCHES "classix_munger\\(globals, state\\)")
    message(FATAL_ERROR "Could not implement Classix Munger")
  endif()
  classix_replace(
    "void InterfaceLib_GetIndString(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetIndString(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetIndString requires an output string");
	const auto outputDetails = globals->allocator.GetDetails(state->r3);
	if (!outputDetails)
		throw std::invalid_argument("GetIndString received an invalid output string");
	const size_t outputOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (outputOffset >= outputDetails->Size())
		throw std::out_of_range("GetIndString output string is too small");
	const size_t outputCapacity = outputDetails->Size() - outputOffset;

	uint8_t* output =
		globals->allocator.ToPointer<uint8_t>(state->r3);
	output[0] = 0;
	const int16_t index = static_cast<int16_t>(state->r5);
	if (index <= 0)
		return;

	auto* resource = globals->resources().GetRawResource(
		Common::FourCharCode("STR#"), static_cast<uint16_t>(state->r4));
	if (resource == nullptr)
		return;
	const uint8_t* data = resource->begin();
	const uint8_t* end = resource->end();
	if (data == nullptr || end == nullptr || end < data ||
			static_cast<size_t>(end - data) < 2)
		throw std::out_of_range("GetIndString string-list resource is truncated");

	const size_t dataSize = static_cast<size_t>(end - data);
	const size_t stringCount =
		(static_cast<size_t>(data[0]) << 8) | data[1];
	if (static_cast<size_t>(index) > stringCount)
		return;

	size_t offset = 2;
	for (int16_t current = 1; current <= index; ++current)
	{
		if (offset >= dataSize)
			throw std::out_of_range("GetIndString string-list entry is missing");
		const size_t length = data[offset++];
		if (length > dataSize - offset)
			throw std::out_of_range("GetIndString string-list entry is truncated");
		if (current == index)
		{
			if (length >= outputCapacity)
				throw std::out_of_range("GetIndString output string is too small");
			output[0] = static_cast<uint8_t>(length);
			std::memcpy(output + 1, data + offset, length);
			return;
		}
		offset += length;
	}
}]=]
    classix_textutils_text "${classix_textutils_text}")
  file(WRITE ${classix_textutils_cpp} "${classix_textutils_text}")
