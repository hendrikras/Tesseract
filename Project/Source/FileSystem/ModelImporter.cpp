#include "ModelImporter.h"

#include "Application.h"
#include "Scene.h"
#include "GameObject.h"
#include "Utils/Logging.h"
#include "Utils/Buffer.h"
#include "Utils/MSTimer.h"
#include "Utils/FileDialog.h"
#include "FileSystem/PrefabImporter.h"
#include "Components/ComponentTransform.h"
#include "Components/ComponentBoundingBox.h"
#include "Components/ComponentMeshRenderer.h"
#include "Components/ComponentAnimation.h"
#include "Resources/ResourceMesh.h"
#include "Resources/ResourceMaterial.h"
#include "Resources/ResourceTexture.h"
#include "Resources/ResourcePrefab.h"
#include "Resources/ResourceAnimation.h"
#include "Resources/ResourceClip.h"
#include "Modules/ModuleResources.h"
#include "Modules/ModuleFiles.h"
#include "ImporterCommon.h"

#include "assimp/mesh.h"
#include "assimp/scene.h"
#include "assimp/cimport.h"
#include "assimp/postprocess.h"
#include "rapidjson/document.h"
#include "rapidjson/prettywriter.h"
#include "rapidjson/error/en.h"

#include <set>

#define JSON_TAG_ROOT "Root"

static UID ImportMesh(const char* modelFilePath, JsonValue jMeta, const aiMesh* assimpMesh, unsigned& resourceIndex, std::vector<const char*>& bones) {
	// Timer to measure importing a mesh
	MSTimer timer;
	timer.Start();

	// Check if mesh is valid
	if (assimpMesh == nullptr) {
		LOG("Error: assimpMesh is null");
		return 0;
	}

	if (assimpMesh->mVertices == nullptr) {
		LOG("Error: assimpMesh->mVertices is null");
		return 0;
	}

	unsigned numVertices = assimpMesh->mNumVertices;
	LOG("ImportMesh: numVertices=%u, numFaces=%u, numBones=%u", numVertices, assimpMesh->mNumFaces, assimpMesh->mNumBones);
	unsigned numIndices = assimpMesh->mNumFaces * 3;
	unsigned materialIndex = assimpMesh->mMaterialIndex;
	unsigned numBones = assimpMesh->mNumBones;

	// Save to custom format buffer
	unsigned positionSize = sizeof(float) * 3;
	unsigned normalSize = sizeof(float) * 3;
	unsigned tangentSize = sizeof(float) * 3;
	unsigned uvSize = sizeof(float) * 2;
	unsigned bonesIDSize = sizeof(unsigned) * 4;
	unsigned weightsSize = sizeof(float) * 4;
	unsigned indexSize = sizeof(unsigned);
	unsigned boneSize = sizeof(unsigned) + sizeof(char) * FILENAME_MAX + sizeof(float) * 10;

	unsigned headerSize = sizeof(unsigned) * 3;
	unsigned vertexSize = positionSize + normalSize + tangentSize + uvSize + bonesIDSize + weightsSize;
	unsigned vertexBufferSize = vertexSize * numVertices;
	unsigned indexBufferSize = indexSize * numIndices;
	unsigned bonesBufferSize = boneSize * numBones;

	size_t size = headerSize + bonesBufferSize + vertexBufferSize + indexBufferSize;
	Buffer<char> buffer = Buffer<char>(size);
	char* cursor = buffer.Data();

	*((unsigned*) cursor) = numVertices;
	cursor += sizeof(unsigned);
	*((unsigned*) cursor) = numIndices;
	cursor += sizeof(unsigned);
	*((unsigned*) cursor) = numBones;
	cursor += sizeof(unsigned);

	std::vector<ResourceMesh::Attach> attaches;
	attaches.resize(numVertices);

	// Issue 1: Add null check for mBones array
	if (assimpMesh->mBones == nullptr && assimpMesh->mNumBones > 0) {
		LOG("Error: mBones is null but mNumBones=%u", assimpMesh->mNumBones);
		return 0;
	}

	for (unsigned i = 0; i < assimpMesh->mNumBones; ++i) {
		aiBone* aiBone = assimpMesh->mBones[i];

		// Issue 2: Add null check for individual bone
		if (aiBone == nullptr) {
			LOG("Warning: Bone %u is null, skipping", i);
			continue;
		}

		bones.push_back(aiBone->mName.C_Str());

		*((unsigned*) cursor) = aiBone->mName.length;
		cursor += sizeof(unsigned);

		memcpy(cursor, aiBone->mName.data, aiBone->mName.length * sizeof(char));
		cursor += FILENAME_MAX * sizeof(char);

		//Transform
		aiVector3D position, scaling;
		aiQuaternion rotation;
		aiBone->mOffsetMatrix.Decompose(scaling, rotation, position);

		//Position
		*((float*) cursor) = position.x;
		cursor += sizeof(float);
		*((float*) cursor) = position.y;
		cursor += sizeof(float);
		*((float*) cursor) = position.z;
		cursor += sizeof(float);

		// Scaling
		*((float*) cursor) = scaling.x;
		cursor += sizeof(float);
		*((float*) cursor) = scaling.y;
		cursor += sizeof(float);
		*((float*) cursor) = scaling.z;
		cursor += sizeof(float);

		// Rotation
		*((float*) cursor) = rotation.x;
		cursor += sizeof(float);
		*((float*) cursor) = rotation.y;
		cursor += sizeof(float);
		*((float*) cursor) = rotation.z;
		cursor += sizeof(float);
		*((float*) cursor) = rotation.w;
		cursor += sizeof(float);

		// Issue 3: Add null check for bone weights array
		if (aiBone->mWeights == nullptr && aiBone->mNumWeights > 0) {
			LOG("Warning: Bone %s has null weights array", aiBone->mName.C_Str());
			continue;
		}

		for (unsigned j = 0; j < aiBone->mNumWeights; j++) {
			aiVertexWeight vtxWeight = aiBone->mWeights[j];

			// Bounds checking to prevent buffer overflow
			if (vtxWeight.mVertexId >= numVertices) {
				LOG("Warning: Bone weight vertex ID %u out of range (max %u)", vtxWeight.mVertexId, numVertices);
				continue;
			}
			if (attaches[vtxWeight.mVertexId].numBones >= 4) {
				// Skip if vertex already has max bones (4)
				continue;
			}

			attaches[vtxWeight.mVertexId].bones[attaches[vtxWeight.mVertexId].numBones] = i;
			attaches[vtxWeight.mVertexId].weights[attaches[vtxWeight.mVertexId].numBones] = vtxWeight.mWeight;
			attaches[vtxWeight.mVertexId].numBones++;
		}
	}
	for (unsigned i = 0; i < assimpMesh->mNumVertices; ++i) {
		aiVector3D* textureCoords = (assimpMesh->mTextureCoords) ? assimpMesh->mTextureCoords[0] : nullptr;
		aiVector3D& vertex = assimpMesh->mVertices[i];


		*((float*) cursor) = vertex.x;
		cursor += sizeof(float);
		*((float*) cursor) = vertex.y;
		cursor += sizeof(float);
		*((float*) cursor) = vertex.z;
		cursor += sizeof(float);

		// Check if Normals exist
		if (assimpMesh->mNormals != nullptr) {
			aiVector3D& normal = assimpMesh->mNormals[i];
			*((float*) cursor) = normal.x;
			cursor += sizeof(float);
			*((float*) cursor) = normal.y;
			cursor += sizeof(float);
			*((float*) cursor) = normal.z;
			cursor += sizeof(float);
		} else {
			*((float*) cursor) = 0;
			cursor += sizeof(float);
			*((float*) cursor) = 0;
			cursor += sizeof(float);
			*((float*) cursor) = 0;
			cursor += sizeof(float);
		}

		// Check if Tangents exist
		if (assimpMesh->mTangents != nullptr) {
			aiVector3D& tangent = assimpMesh->mTangents[i];
			*((float*) cursor) = tangent.x;
			cursor += sizeof(float);
			*((float*) cursor) = tangent.y;
			cursor += sizeof(float);
			*((float*) cursor) = tangent.z;
			cursor += sizeof(float);
		} else {
			*((float*) cursor) = 0;
			cursor += sizeof(float);
			*((float*) cursor) = 0;
			cursor += sizeof(float);
			*((float*) cursor) = 0;
			cursor += sizeof(float);
		}
		*((float*) cursor) = textureCoords != nullptr ? textureCoords[i].x : 0;
		cursor += sizeof(float);
		*((float*) cursor) = textureCoords != nullptr ? textureCoords[i].y : 0;
		cursor += sizeof(float);

		float weight = attaches[i].weights[0] + attaches[i].weights[1] + attaches[i].weights[2] + attaches[i].weights[3];

		*((unsigned*) cursor) = attaches[i].bones[0];
		cursor += sizeof(unsigned);
		*((unsigned*) cursor) = attaches[i].bones[1];
		cursor += sizeof(unsigned);
		*((unsigned*) cursor) = attaches[i].bones[2];
		cursor += sizeof(unsigned);
		*((unsigned*) cursor) = attaches[i].bones[3];
		cursor += sizeof(unsigned);

		// Avoid division by zero when mesh has no bones
		if (weight > 0.0f) {
			*((float*) cursor) = attaches[i].weights[0] / weight;
			cursor += sizeof(float);
			*((float*) cursor) = attaches[i].weights[1] / weight;
			cursor += sizeof(float);
			*((float*) cursor) = attaches[i].weights[2] / weight;
			cursor += sizeof(float);
			*((float*) cursor) = attaches[i].weights[3] / weight;
			cursor += sizeof(float);
		} else {
			*((float*) cursor) = 0.0f;
			cursor += sizeof(float);
			*((float*) cursor) = 0.0f;
			cursor += sizeof(float);
			*((float*) cursor) = 0.0f;
			cursor += sizeof(float);
			*((float*) cursor) = 0.0f;
			cursor += sizeof(float);
		}
	}

	// Issue 4: Add null check for mFaces array
	if (assimpMesh->mFaces == nullptr && assimpMesh->mNumFaces > 0) {
		LOG("Error: mFaces is null but mNumFaces=%u", assimpMesh->mNumFaces);
		return 0;
	}

	for (unsigned i = 0; i < assimpMesh->mNumFaces; ++i) {
		aiFace& assimpFace = assimpMesh->mFaces[i];

		// Assume triangles have 3 indices per face
		if (assimpFace.mNumIndices != 3) {
			LOG("Found a face with %i vertices. Discarded.", assimpFace.mNumIndices);

			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			continue;
		}

		// Issue 5: Add null check for face indices
		if (assimpFace.mIndices == nullptr) {
			LOG("Warning: Face %u has null indices", i);
			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			*((unsigned*) cursor) = 0;
			cursor += sizeof(unsigned);
			continue;
		}

		*((unsigned*) cursor) = assimpFace.mIndices[0];
		cursor += sizeof(unsigned);
		*((unsigned*) cursor) = assimpFace.mIndices[1];
		cursor += sizeof(unsigned);
		*((unsigned*) cursor) = assimpFace.mIndices[2];
		cursor += sizeof(unsigned);
	}

	// Create mesh resource
	std::unique_ptr<ResourceMesh> mesh = ImporterCommon::CreateResource<ResourceMesh>(assimpMesh->mName.C_Str(), modelFilePath, jMeta, resourceIndex);

	// Save resource meta file
	bool saved = ImporterCommon::SaveResourceMetaFile(mesh.get());
	if (!saved) {
		LOG("Failed to save mesh resource meta file.");
		return false;
	}

	// Save to file
	saved = App->files->Save(mesh->GetResourceFilePath().c_str(), buffer);
	if (!saved) {
		LOG("Failed to save mesh resource file.");
		return 0;
	}

	// Send resource creation event
	App->resources->SendCreateResourceEvent(mesh);

	unsigned timeMs = timer.Stop();
	LOG("Mesh imported in %ums", timeMs);
	return mesh->GetId();
}

static std::pair<UID, UID> ImportAnimation(const char* modelFilePath, JsonValue jMeta, const aiAnimation* aiAnim, const aiScene* assimpScene, unsigned& resourceIndex, unsigned animationIndex) {
	// Timer to measure importing an animation
	MSTimer timer;
	timer.Start();

	// Issue 6: Add null/bounds check for aiAnim and mChannels
	if (aiAnim == nullptr) {
		LOG("Error: aiAnim is null");
		return {0, 0};
	}
	if (aiAnim->mChannels == nullptr || aiAnim->mNumChannels == 0) {
		LOG("Error: Animation has no channels");
		return {0, 0};
	}
	if (aiAnim->mChannels[0] == nullptr) {
		LOG("Error: First channel is null");
		return {0, 0};
	}

	unsigned headerSize = sizeof(unsigned) * 2 + sizeof(float);

	unsigned numKeyFrames = std::max(aiAnim->mChannels[0]->mNumPositionKeys, aiAnim->mChannels[0]->mNumRotationKeys);
	unsigned numChannels = aiAnim->mNumChannels;

	unsigned keyFrameVSize = sizeof(ResourceAnimation::Channel);
	unsigned keyFrameKSize = FILENAME_MAX / 2 * sizeof(char);
	unsigned keyFrameKLengthSize = sizeof(unsigned);
	unsigned keyFrameTotalSize = keyFrameVSize + keyFrameKSize + keyFrameKLengthSize;
	unsigned bufferSize = headerSize + numKeyFrames * numChannels * keyFrameTotalSize;

	Buffer<char> buffer(bufferSize);
	char* cursor = buffer.Data();

	float ticks = static_cast<float>(aiAnim->mTicksPerSecond);
	float duration = static_cast<float>(aiAnim->mDuration);
	float durationInSeconds = ticks > 0 ? (duration / ticks) : 0;
	*((float*) cursor) = durationInSeconds;
	cursor += sizeof(float);

	std::vector<ResourceAnimation::KeyFrameChannels> keyFrames;
	keyFrames.resize(numKeyFrames);

	// Issue 7: Add null check for rootNode
	aiNode* rootNode = assimpScene->mRootNode;
	if (rootNode == nullptr) {
		LOG("Error: Scene has no root node");
		return {0, 0};
	}

	std::set<std::string> uniqueChannels;
	for (unsigned int i = 0; i < aiAnim->mNumChannels; ++i) {
		aiNodeAnim* aiChannel = aiAnim->mChannels[i];
		if (aiChannel == nullptr) {
			LOG("Warning: Channel %u is null, skipping", i);
			continue;
		}

		std::string channelName(aiChannel->mNodeName.C_Str());

		// Issue 8: Add null check for FindNode result
		aiNode* selectedNode = rootNode->FindNode(channelName.c_str());
		if (selectedNode == nullptr) {
			LOG("Warning: Could not find node for channel %s", channelName.c_str());
			continue;
		}

		size_t pos = channelName.find("_$AssimpFbx$");
		if (pos != std::string::npos) {
			// Issue 9: Add bounds check for children access
			if (selectedNode->mNumChildren == 0) {
				uniqueChannels.insert(channelName);
			} else if (selectedNode->mChildren != nullptr && selectedNode->mChildren[0] != nullptr) {
				if (std::string(selectedNode->mChildren[0]->mName.C_Str()).find(channelName.substr(0, pos)) == std::string::npos) {
					uniqueChannels.insert(channelName);
				} else if (std::string(selectedNode->mChildren[0]->mName.C_Str()).find("_$AssimpFbx$") == std::string::npos) {
					uniqueChannels.insert(channelName);
				}
			} else {
				uniqueChannels.insert(channelName);
			}
		}

		// Issue 10: Add null check for key arrays
		if (aiChannel->mRotationKeys == nullptr || aiChannel->mPositionKeys == nullptr) {
			LOG("Warning: Channel %s has null key arrays", channelName.c_str());
			continue;
		}
		if (aiChannel->mNumRotationKeys == 0 || aiChannel->mNumPositionKeys == 0) {
			LOG("Warning: Channel %s has no keys", channelName.c_str());
			continue;
		}

		unsigned int frame = 0;

		for (unsigned int j = 0; j < numKeyFrames; ++j) {
			aiQuaternion aiQuat = (aiChannel->mNumRotationKeys > 1) ? aiChannel->mRotationKeys[j].mValue : aiChannel->mRotationKeys[0].mValue;
			aiVector3D aiV3D = (aiChannel->mNumPositionKeys > 1) ? aiChannel->mPositionKeys[j].mValue : aiChannel->mPositionKeys[0].mValue;

			ResourceAnimation::Channel channel = keyFrames[frame].channels[channelName];
			channel.rotation = Quat(aiQuat.x, aiQuat.y, aiQuat.z, aiQuat.w);
			channel.tranlation = float3(aiV3D.x, aiV3D.y, aiV3D.z);

			keyFrames[frame++].channels[channelName] = channel;
		}
	}

	// Post-processing: fuse nodes with same name
	for (ResourceAnimation::KeyFrameChannels& keyFrame : keyFrames) {
		for (auto itj = uniqueChannels.begin(); itj != uniqueChannels.end(); ++itj) {
			// Issue 11: Add null check in node traversal
			aiNode* foundNode = rootNode->FindNode((*itj).c_str());
			if (foundNode == nullptr) {
				LOG("Warning: Could not find node for unique channel %s", (*itj).c_str());
				continue;
			}
			aiNode* node = foundNode->mParent;
			if (node == nullptr) {
				LOG("Warning: Node %s has no parent", (*itj).c_str());
				continue;
			}

			ResourceAnimation::Channel channel = keyFrame.channels[*itj];
			size_t pos = (*itj).find("_$AssimpFbx$");
			if (pos != std::string::npos) {
				std::string channelName = (*itj).substr(0, pos);
				while (node != nullptr && std::string(node->mName.C_Str()).find(channelName) != std::string::npos) {
					if (keyFrame.channels.find(node->mName.C_Str()) != keyFrame.channels.end()) {
						channel.rotation = keyFrame.channels[node->mName.C_Str()].rotation * channel.rotation;
						channel.tranlation = keyFrame.channels[node->mName.C_Str()].tranlation + keyFrame.channels[node->mName.C_Str()].rotation.Transform(channel.tranlation);
						keyFrame.channels.erase(node->mName.C_Str());
					} else {
						aiVector3D scaling, translation;
						aiQuaternion rotation;
						node->mTransformation.Decompose(scaling, rotation, translation);
						channel.rotation = Quat(rotation.x, rotation.y, rotation.z, rotation.w) * channel.rotation;
						channel.tranlation = float3(translation.x, translation.y, translation.z) + Quat(rotation.x, rotation.y, rotation.z, rotation.w).Transform(channel.tranlation);
					}
					node = node->mParent;
				}
				keyFrame.channels.erase(*itj);
				aiNode* channelNode = rootNode->FindNode(channelName.c_str());
				if (keyFrame.channels.find(channelName) == keyFrame.channels.end() && channelNode) {
					aiVector3D scaling, translation;
					aiQuaternion rotation;
					channelNode->mTransformation.Decompose(scaling, rotation, translation);

					ResourceAnimation::Channel& c = keyFrame.channels[channelName];
					c.rotation = channel.rotation * Quat(rotation.x, rotation.y, rotation.z, rotation.w);
					c.tranlation = channel.tranlation + channel.rotation.Transform(float3(translation.x, translation.y, translation.z));
				} else {
					ResourceAnimation::Channel& c = keyFrame.channels[channelName];
					c.rotation = channel.rotation * c.rotation;
					c.tranlation = channel.tranlation + channel.rotation.Transform(c.tranlation);
				}
			}
		}
	}

	// Issue 12: Add bounds check on keyFrames
	if (keyFrames.empty()) {
		LOG("Error: No keyframes to export");
		return {0, 0};
	}

	*((unsigned*) cursor) = keyFrames.size();
	cursor += sizeof(unsigned);

	*((unsigned*) cursor) = keyFrames[0].channels.size();
	cursor += sizeof(unsigned);

	for (const ResourceAnimation::KeyFrameChannels& keyFrame : keyFrames) {
		for (const auto& entry : keyFrame.channels) {
			const std::string& channelName = entry.first;
			const ResourceAnimation::Channel& channel = entry.second;

			*((unsigned*) cursor) = channelName.length();
			cursor += sizeof(unsigned);

			memcpy(cursor, channelName.data(), channelName.size() * sizeof(char));
			cursor += (FILENAME_MAX / 2) * sizeof(char);

			// Translation
			*((float*) cursor) = channel.tranlation.x;
			cursor += sizeof(float);
			*((float*) cursor) = channel.tranlation.y;
			cursor += sizeof(float);
			*((float*) cursor) = channel.tranlation.z;
			cursor += sizeof(float);

			// Rotation
			*((float*) cursor) = channel.rotation.x;
			cursor += sizeof(float);
			*((float*) cursor) = channel.rotation.y;
			cursor += sizeof(float);
			*((float*) cursor) = channel.rotation.z;
			cursor += sizeof(float);
			*((float*) cursor) = channel.rotation.w;
			cursor += sizeof(float);
		}
	}

	// Create animation
	std::unique_ptr<ResourceAnimation> animation = ImporterCommon::CreateResource<ResourceAnimation>(aiAnim->mName.C_Str(), modelFilePath, jMeta, resourceIndex);

	// Save resource meta file
	bool animationSaved = ImporterCommon::SaveResourceMetaFile(animation.get());
	if (!animationSaved) {
		LOG("Failed to save animation resource meta file.");
		return {0, 0};
	}

	// Save animation to file
	animationSaved = App->files->Save(animation->GetResourceFilePath().c_str(), buffer);
	if (!animationSaved) {
		LOG("Failed to save animation resource file.");
		return {0, 0};
	}

	// Send resource creation event
	App->resources->SendCreateResourceEvent(animation);

	// Load animation to create basic clip
	animation->Load();
	DEFER {
		animation->Unload();
	};

	// Create clip
	std::unique_ptr<ResourceClip> clip = ImporterCommon::CreateResource<ResourceClip>(aiAnim->mName.C_Str(), modelFilePath, jMeta, resourceIndex);
	clip->Init("clip" + std::to_string(animationIndex), animation->GetId(), 0, animation->keyFrames.size() - 1, true);
	clip->frameRate = animation->duration / animation->keyFrames.size();
	// Save resource meta file
	bool clipSaved = ImporterCommon::SaveResourceMetaFile(clip.get());
	if (!clipSaved) {
		LOG("Failed to save clip resource meta file.");
		return {0, 0};
	}

	// Save clip to file
	clipSaved = clip->SaveToFile(clip->GetResourceFilePath().c_str());
	if (!clipSaved) {
		return {0, 0};
	}

	// Send resource creation event
	App->resources->SendCreateResourceEvent(clip);

	unsigned timeMs = timer.Stop();
	LOG("Animation imported in %ums", timeMs);
	return {animation->GetId(), clip->GetId()};
}

static void ImportNode(const char* modelFilePath, JsonValue jMeta, const aiScene* assimpScene, const aiNode* node, Scene* scene, GameObject* parent, std::vector<UID>& materialIds, const float4x4& accumulatedTransform, unsigned& resourceIndex, std::vector<const char*>& bones) {
	// Early return if node is null
	if (node == nullptr) {
		LOG("Warning: ImportNode called with null node");
		return;
	}

	std::string name = node->mName.C_Str();
	LOG("Importing node: \"%s\"", name.c_str());

	// Issue 13: Add null check for children array
	if (node->mChildren == nullptr && node->mNumChildren > 0) {
		LOG("Warning: Node %s has null children array but mNumChildren=%u", name.c_str(), node->mNumChildren);
	}

	if (name.find("$AssimpFbx$") != std::string::npos) { // Auxiliary node
		// Import children nodes
		for (unsigned int i = 0; i < node->mNumChildren; ++i) {
			if (node->mChildren == nullptr || node->mChildren[i] == nullptr) {
				LOG("Warning: Child %u of node %s is null", i, name.c_str());
				continue;
			}
			const float4x4& transform = accumulatedTransform * (*(float4x4*) &node->mTransformation);
			ImportNode(modelFilePath, jMeta, assimpScene, node->mChildren[i], scene, parent, materialIds, transform, resourceIndex, bones);
		}
	} else { // Normal node
		// Create GameObject
		GameObject* gameObject = scene->CreateGameObject(parent, GenerateUID(), name.c_str());

		// Load transform
		ComponentTransform* transform = gameObject->CreateComponent<ComponentTransform>();
		const float4x4& matrix = accumulatedTransform * (*(float4x4*) &node->mTransformation);
		float3 position;
		Quat rotation;
		float3 scale;
		matrix.Decompose(position, rotation, scale);
		transform->SetPosition(position);
		transform->SetRotation(rotation);
		transform->SetScale(scale);
		LOG("Transform: (%f, %f, %f), (%f, %f, %f, %f), (%f, %f, %f)", position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, rotation.w, scale.x, scale.y, scale.z);

		// Save min and max points
		vec minPoint = vec(FLOAT_INF, FLOAT_INF, FLOAT_INF);
		vec maxPoint = vec(-FLOAT_INF, -FLOAT_INF, -FLOAT_INF);

		// Issue 14: Add null check for mMeshes array
		if (node->mMeshes == nullptr && node->mNumMeshes > 0) {
			LOG("Warning: Node %s has null meshes array but mNumMeshes=%u", name.c_str(), node->mNumMeshes);
		}

		// Load meshes
		for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
			LOG("Importing meshRenderer %i", i);

			// Issue 14: Add bounds check for mesh index
			if (node->mMeshes == nullptr) {
				LOG("Warning: Node has null meshes array");
				continue;
			}
			unsigned meshIndex = node->mMeshes[i];
			if (meshIndex >= assimpScene->mNumMeshes) {
				LOG("Warning: Mesh index %u out of bounds (max %u)", meshIndex, assimpScene->mNumMeshes);
				continue;
			}
			if (assimpScene->mMeshes == nullptr) {
				LOG("Warning: Scene has null meshes array");
				continue;
			}
			aiMesh* assimpMesh = assimpScene->mMeshes[meshIndex];
			if (assimpMesh == nullptr) {
				LOG("Warning: Mesh %u is null", meshIndex);
				continue;
			}

			ComponentMeshRenderer* meshRenderer = gameObject->CreateComponent<ComponentMeshRenderer>();
			meshRenderer->SetMeshInternal(ImportMesh(modelFilePath, jMeta, assimpMesh, resourceIndex, bones));
			if (assimpMesh->mMaterialIndex < materialIds.size()) { meshRenderer->SetMaterialInternal(materialIds[assimpMesh->mMaterialIndex]); } else { LOG("Warning: Material index out of bounds"); }

			// Update min and max points
			if (assimpMesh->mVertices != nullptr) {
				for (unsigned int j = 0; j < assimpMesh->mNumVertices; ++j) {
					aiVector3D vertex = assimpMesh->mVertices[j];
					if (vertex.x < minPoint.x) minPoint.x = vertex.x;
					if (vertex.y < minPoint.y) minPoint.y = vertex.y;
					if (vertex.z < minPoint.z) minPoint.z = vertex.z;
					if (vertex.x > maxPoint.x) maxPoint.x = vertex.x;
					if (vertex.y > maxPoint.y) maxPoint.y = vertex.y;
					if (vertex.z > maxPoint.z) maxPoint.z = vertex.z;
				}
			}
		}

		// Create bounding box
		if (minPoint.x < maxPoint.x) {
			ComponentBoundingBox* boundingBox = gameObject->CreateComponent<ComponentBoundingBox>();
			boundingBox->SetLocalBoundingBox(AABB(minPoint, maxPoint));
		}

		// Import children nodes
		for (unsigned int i = 0; i < node->mNumChildren; ++i) {
			if (node->mChildren == nullptr || node->mChildren[i] == nullptr) {
				LOG("Warning: Child %u of node %s is null", i, name.c_str());
				continue;
			}
			ImportNode(modelFilePath, jMeta, assimpScene, node->mChildren[i], scene, gameObject, materialIds, float4x4::identity, resourceIndex, bones);
		}
	}
}

static bool IsInBones(aiNode* bone, const std::vector<const char*>& bones) {
	if (bone == nullptr) return false;
	for (const char* b : bones) {
		if (std::strcmp(bone->mName.C_Str(), b) != 0) continue;

		return true;
	}
	return false;
}

static aiNode* SearchRootBone(aiNode* rootBone, aiNode* rootBoneParent, const std::vector<const char*>& bones) {
	// Issue 20: Add null checks
	if (rootBone == nullptr || rootBoneParent == nullptr) {
		return rootBone;
	}

	bool foundInBones = false;
	do {
		// Ignore assimp middle nodes
		std::string name = rootBoneParent->mName.C_Str();
		while (name.find("$AssimpFbx$") != std::string::npos) {
			// Issue 20: Add null check for mParent
			if (rootBoneParent->mParent == nullptr) {
				break;
			}
			rootBoneParent = rootBoneParent->mParent;
			name = rootBoneParent->mName.C_Str();
		}
		// Find if node in bones
		foundInBones = IsInBones(rootBoneParent, bones);
		if (foundInBones) {
			rootBone = rootBoneParent;
			// Issue 20: Add null check for mParent
			if (rootBone->mParent == nullptr) {
				break;
			}
			rootBoneParent = rootBone->mParent;
		}
	} while (foundInBones);

	// Check whether selected root bone has siblings that are bones
	// Issue 13: Add null check for children array
	if (rootBoneParent->mChildren == nullptr && rootBoneParent->mNumChildren > 0) {
		LOG("Warning: RootBoneParent has null children array");
		return rootBone;
	}

	for (unsigned int i = 0; i < rootBoneParent->mNumChildren; ++i) {
		if (rootBoneParent->mChildren[i] == nullptr) continue;
		if (rootBoneParent->mChildren[i] == rootBone) continue;

		if (IsInBones(rootBoneParent->mChildren[i], bones)) {
			rootBone = rootBoneParent;
			break;
		}
	}
	return rootBone;
}

bool ModelImporter::ImportModel(const char* filePath, JsonValue jMeta) {
	// Timer to measure importing a model
	MSTimer timer;
	timer.Start();

	// Check for extension support
	std::string extension = FileDialog::GetFileExtension(filePath);
	if (!aiIsExtensionSupported(extension.c_str())) {
		LOG("Extension is not supported by assimp: \"%s\".", extension.c_str());
		return false;
	}

	// Import model
	LOG("Importing scene from path: \"%s\".", filePath);
	const aiScene* assimpScene = aiImportFile(filePath, aiProcessPreset_TargetRealtime_MaxQuality);
	DEFER {
		aiReleaseImport(assimpScene);
	};
	if (!assimpScene) {
		LOG("Error importing scene: %s", filePath, aiGetErrorString());
		return false;
	}

	// Issue 15: Add null check for mRootNode
	if (assimpScene->mRootNode == nullptr) {
		LOG("Error: Scene has no root node");
		return false;
	}

	// Initialize resource accumulator
	unsigned resourceIndex = 0;

	// Issue 16: Add null check for mMaterials array
	if (assimpScene->mMaterials == nullptr && assimpScene->mNumMaterials > 0) {
		LOG("Warning: Scene has null materials array but mNumMaterials=%u", assimpScene->mNumMaterials);
	}

	// Import materials
	std::vector<UID> materialIds;
	for (unsigned i = 0; i < assimpScene->mNumMaterials; ++i) {
		if (assimpScene->mMaterials == nullptr) {
			LOG("Warning: Scene has null materials array");
			break;
		}
		LOG("Loading material %i...", i);
		aiMaterial* assimpMaterial = assimpScene->mMaterials[i];
		if (assimpMaterial == nullptr) {
			LOG("Warning: Material %u is null", i);
			materialIds.push_back(0);
			continue;
		}

		aiString materialName;
		assimpMaterial->Get(AI_MATKEY_NAME, materialName);
		std::unique_ptr<ResourceMaterial> material = ImporterCommon::CreateResource<ResourceMaterial>(materialName.C_Str(), filePath, jMeta, resourceIndex);

		aiString materialFilePath;
		aiTextureMapping mapping;
		aiColor4D color;
		unsigned uvIndex;

		if (assimpMaterial->GetTexture(aiTextureType_DIFFUSE, 0, &materialFilePath, &mapping, &uvIndex) == AI_SUCCESS) {
			// Check if the material is valid for our purposes
			assert(mapping == aiTextureMapping_UV);
			assert(uvIndex == 0);

			// Try to load from the path given in the model file
			LOG("Trying to import diffuse texture...");
			std::list<UID> textureResourceIds = App->resources->ImportAssetResources(materialFilePath.C_Str());

			// Try to load relative to the model folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to model folder...");
				std::string modelFolderPath = FileDialog::GetFileFolder(filePath);
				std::string modelFolderMaterialFilePath = modelFolderPath + "/" + materialFilePath.C_Str();
				textureResourceIds = App->resources->ImportAssetResources(modelFolderMaterialFilePath.c_str());
			}

			// Try to load relative to the textures folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to textures folder...");
				std::string materialFile = FileDialog::GetFileNameAndExtension(materialFilePath.C_Str());
				std::string texturesFolderMaterialFileDir = std::string(TEXTURES_PATH) + "/" + materialFile;
				textureResourceIds = App->resources->ImportAssetResources(texturesFolderMaterialFileDir.c_str());
			}

			if (textureResourceIds.empty()) {
				LOG("Unable to find diffuse texture file.");
			} else {
				LOG("Diffuse texture imported successfuly.");
				material->diffuseMapId = textureResourceIds.front();
			}
		} else {
			LOG("Diffuse texture not found.");
		}

		if (assimpMaterial->GetTexture(aiTextureType_SPECULAR, 0, &materialFilePath, &mapping, &uvIndex) == AI_SUCCESS) {
			// Check if the material is valid for our purposes
			assert(mapping == aiTextureMapping_UV);
			assert(uvIndex == 0);

			// Try to load from the path given in the model file
			LOG("Trying to import specular texture...");
			std::list<UID> textureResourceIds = App->resources->ImportAssetResources(materialFilePath.C_Str());

			// Try to load relative to the model folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to model folder...");
				std::string modelFolderPath = FileDialog::GetFileFolder(filePath);
				std::string modelFolderMaterialFilePath = modelFolderPath + "/" + materialFilePath.C_Str();
				textureResourceIds = App->resources->ImportAssetResources(modelFolderMaterialFilePath.c_str());
			}

			// Try to load relative to the textures folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to textures folder...");
				std::string materialFileName = FileDialog::GetFileName(materialFilePath.C_Str());
				std::string texturesFolderMaterialFileDir = std::string(TEXTURES_PATH) + "/" + materialFileName + DDS_TEXTURE_EXTENSION;
				textureResourceIds = App->resources->ImportAssetResources(texturesFolderMaterialFileDir.c_str());
			}

			if (textureResourceIds.empty()) {
				LOG("Unable to find specular texture file.");
			} else {
				LOG("Specular texture imported successfuly.");
				material->specularMapId = textureResourceIds.front();
			}
		} else {
			LOG("Specular texture not found.");
		}

		if (assimpMaterial->GetTexture(aiTextureType_METALNESS, 0, &materialFilePath, &mapping, &uvIndex) == AI_SUCCESS) {
			// Check if the material is valid for our purposes
			assert(mapping == aiTextureMapping_UV);
			assert(uvIndex == 0);

			// Try to load from the path given in the model file
			LOG("Trying to import metalness texture...");
			std::list<UID> textureResourceIds = App->resources->ImportAssetResources(materialFilePath.C_Str());

			// Try to load relative to the model folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to model folder...");
				std::string modelFolderPath = FileDialog::GetFileFolder(filePath);
				std::string modelFolderMaterialFilePath = modelFolderPath + "/" + materialFilePath.C_Str();
				textureResourceIds = App->resources->ImportAssetResources(modelFolderMaterialFilePath.c_str());
			}

			// Try to load relative to the textures folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to textures folder...");
				std::string materialFileName = FileDialog::GetFileName(materialFilePath.C_Str());
				std::string texturesFolderMaterialFileDir = std::string(TEXTURES_PATH) + "/" + materialFileName + DDS_TEXTURE_EXTENSION;
				textureResourceIds = App->resources->ImportAssetResources(texturesFolderMaterialFileDir.c_str());
			}

			if (textureResourceIds.empty()) {
				LOG("Unable to find metalness texture file.");
			} else {
				LOG("Metalness texture imported successfuly.");
				material->metallicMapId = textureResourceIds.front();
			}
		} else {
			LOG("Metalness texture not found.");
		}

		if (assimpMaterial->GetTexture(aiTextureType_NORMALS, 0, &materialFilePath, &mapping, &uvIndex) == AI_SUCCESS) {
			// Check if the material is valid for our purposes
			assert(mapping == aiTextureMapping_UV);
			assert(uvIndex == 0);

			// Try to load from the path given in the model file
			LOG("Trying to import normals texture...");
			std::list<UID> textureResourceIds = App->resources->ImportAssetResources(materialFilePath.C_Str());

			// Try to load relative to the model folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to model folder...");
				std::string modelFolderPath = FileDialog::GetFileFolder(filePath);
				std::string modelFolderMaterialFilePath = modelFolderPath + "/" + materialFilePath.C_Str();
				textureResourceIds = App->resources->ImportAssetResources(modelFolderMaterialFilePath.c_str());
			}

			// Try to load relative to the textures folder
			if (textureResourceIds.empty()) {
				LOG("Trying to import texture relative to textures folder...");
				std::string materialFileName = FileDialog::GetFileName(materialFilePath.C_Str());
				std::string texturesFolderMaterialFileDir = std::string(TEXTURES_PATH) + "/" + materialFileName + DDS_TEXTURE_EXTENSION;
				textureResourceIds = App->resources->ImportAssetResources(texturesFolderMaterialFileDir.c_str());
			}

			if (textureResourceIds.empty()) {
				LOG("Unable to find normals texture file.");
			} else {
				LOG("Normals texture imported successfuly.");
				material->normalMapId = textureResourceIds.front();
			}
		} else {
			LOG("Normals texture not found.");
		}

		assimpMaterial->Get(AI_MATKEY_COLOR_DIFFUSE, material->diffuseColor);
		assimpMaterial->Get(AI_MATKEY_COLOR_SPECULAR, material->specularColor);
		assimpMaterial->Get(AI_MATKEY_SHININESS, material->smoothness);

		// Save resource meta file
		ImporterCommon::SaveResourceMetaFile(material.get());

		// Save material
		material->SaveToFile(material->GetResourceFilePath().c_str());

		// Send resource creation event
		App->resources->SendCreateResourceEvent(material);

		materialIds.push_back(material->GetId());
		LOG("Material imported.");
	}

	// Import nodes
	Scene scene(1000);
	LOG("Importing scene tree.");
	GameObject* root = scene.CreateGameObject(nullptr, GenerateUID(), "Root");
	root->CreateComponent<ComponentTransform>();

	std::vector<const char*> bones;
	ImportNode(filePath, jMeta, assimpScene, assimpScene->mRootNode, &scene, root, materialIds, float4x4::identity, resourceIndex, bones);

	// Load animations
	if (assimpScene->mNumAnimations > 0) {
		LOG("Importing animations");

		// Import animations
		for (unsigned int i = 0; i < assimpScene->mNumAnimations; ++i) {
			if (assimpScene->mAnimations == nullptr || assimpScene->mAnimations[i] == nullptr) {
				LOG("Warning: Animation %u is null", i);
				continue;
			}
			ImportAnimation(filePath, jMeta, assimpScene->mAnimations[i], assimpScene, resourceIndex, i);
		}

		// Issue 17: Add bounds check for GetChildren access
		auto& rootChildren = root->GetChildren();
		if (!rootChildren.empty() && rootChildren[0] != nullptr) {
			rootChildren[0]->CreateComponent<ComponentAnimation>();
		} else {
			LOG("Error: Root has no children to add animation component");
		}
	}

	aiNode* rootBone = nullptr;

	if (!bones.empty()) {
		// Issue 18: Add null check for FindNode result
		rootBone = assimpScene->mRootNode->FindNode(bones[0]);
		if (rootBone == nullptr) {
			LOG("Warning: Could not find root bone node for %s", bones[0]);
		} else {
			aiNode* rootBoneParent = rootBone->mParent;
			if (rootBoneParent != nullptr) {
				rootBone = SearchRootBone(rootBone, rootBoneParent, bones);
			}
		}
	}

	if (!bones.empty() && rootBone != nullptr) {
		// Issue 19: Add null check for FindDescendant result
		GameObject* rootBoneGO = root->FindDescendant(rootBone->mName.C_Str());
		if (rootBoneGO == nullptr) {
			LOG("Warning: Could not find root bone GameObject for %s", rootBone->mName.C_Str());
		} else {
			// Issue 17: Add bounds check for GetChildren access
			auto& rootChildren = root->GetChildren();
			if (!rootChildren.empty() && rootChildren[0] != nullptr) {
				rootChildren[0]->SetRootBone(rootBoneGO);

				std::unordered_map<std::string, GameObject*> goBones;
				goBones[rootBoneGO->name] = rootBoneGO;
				CacheBones(rootBoneGO, goBones);

				for (GameObject* child : rootChildren[0]->GetChildren()) {
					if (child != nullptr && child->name != rootBoneGO->name) {
						SaveBones(child, goBones);
					}
				}
			} else {
				LOG("Error: Root has no children to set root bone");
			}
		}
	}

	// Create prefab resource
	std::unique_ptr<ResourcePrefab> prefab = ImporterCommon::CreateResource<ResourcePrefab>(FileDialog::GetFileName(filePath).c_str(), filePath, jMeta, resourceIndex);

	// Save resource meta file
	bool saved = ImporterCommon::SaveResourceMetaFile(prefab.get());
	if (!saved) {
		LOG("Failed to save prefab resource meta file.");
		return false;
	}

	// Issue 17: Add bounds check before saving prefab
	auto& rootChildren = root->GetChildren();
	if (rootChildren.empty() || rootChildren[0] == nullptr) {
		LOG("Error: Root has no children to save as prefab");
		scene.DestroyGameObject(root);
		return false;
	}

	// Save prefab
	PrefabImporter::SavePrefab(prefab->GetResourceFilePath().c_str(), rootChildren[0]);

	// Send resource creation event
	App->resources->SendCreateResourceEvent(prefab);

	// Delete temporary GameObject
	scene.DestroyGameObject(root);

	unsigned timeMs = timer.Stop();
	LOG("Scene imported in %ums.", timeMs);
	return true;
}

void ModelImporter::CacheBones(GameObject* node, std::unordered_map<std::string, GameObject*>& goBones) {
	if (node == nullptr) return;
	for (GameObject* child : node->GetChildren()) {
		if (child == nullptr) continue;
		goBones[child->name] = child;
		CacheBones(child, goBones);
	}
}

void ModelImporter::SaveBones(GameObject* node, std::unordered_map<std::string, GameObject*>& goBones) {
	if (node == nullptr) return;
	for (ComponentMeshRenderer& meshRenderer : node->GetComponents<ComponentMeshRenderer>()) {
		meshRenderer.SetGameObjectBones(goBones);
	}

	for (GameObject* child : node->GetChildren()) {
		if (child == nullptr) continue;
		SaveBones(child, goBones);
	}
}
