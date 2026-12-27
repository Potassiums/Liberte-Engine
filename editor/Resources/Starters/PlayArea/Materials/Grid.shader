{
	"format": 1,
	"kind": "Shader",
	"version": 1,
	"shader": {
		"Nodes": [
			{
				"Id": 1,
				"Kind": "Output",
				"Label": "",
				"Position": [0, 0],
				"Values": {
					"BaseColor": [0.6, 0.6, 0.6],
					"Metallic": 0,
					"Roughness": 0.5,
					"Alpha": 1,
					"AmbientOcclusion": 1,
					"EmissionColor": [1, 1, 1],
					"EmissionStrength": 0
				},
				"Image": null,
				"Stops": [],
				"Code": "",
				"OpenGroups": [],
				"IsFolded": false,
				"IsMuted": false,
				"HasPicture": false
			},
			{
				"Id": 2,
				"Kind": "MaterialValues",
				"Label": "",
				"Position": [-728, 69],
				"Values": {},
				"Image": null,
				"Stops": [],
				"Code": "",
				"OpenGroups": [],
				"IsFolded": false,
				"IsMuted": false,
				"HasPicture": false
			},
			{
				"Id": 5,
				"Kind": "Color",
				"Label": "Line Colour",
				"Position": [-738, 271],
				"Values": {
					"Color": [0, 0, 0]
				},
				"Image": null,
				"Stops": [],
				"Code": "",
				"OpenGroups": [],
				"IsFolded": false,
				"IsMuted": false,
				"HasPicture": false
			},
			{
				"Id": 3,
				"Kind": "Mix",
				"Label": "Line over Ground",
				"Position": [-504, 120],
				"Values": {
					"Factor": 0.64,
					"A": [0.5, 0.5, 0.5],
					"B": [0.5, 0.5, 0.5],
					"Blend": "Mix",
					"Clamp": false,
					"AsOnScreen": false
				},
				"Image": null,
				"Stops": [],
				"Code": "",
				"OpenGroups": [],
				"IsFolded": false,
				"IsMuted": false,
				"HasPicture": false
			},
			{
				"Id": 4,
				"Kind": "GridTexture",
				"Label": "",
				"Position": [-264, 0],
				"Values": {
					"Color": [0.6, 0.6, 0.6],
					"LineColor": [0.2, 0.2, 0.2],
					"Size": 1,
					"Thickness": 0.035,
					"Parts": 4,
					"ThinThickness": 0.006,
					"ThinStrength": 0.23,
					"Follows": "Thing"
				},
				"Image": null,
				"Stops": [],
				"Code": "",
				"OpenGroups": [],
				"IsFolded": false,
				"IsMuted": false,
				"HasPicture": false
			}
		],
		"Wires": [
			[2, "Color", 3, "A"],
			[5, "Color", 3, "B"],
			[2, "Color", 4, "Color"],
			[3, "Color", 4, "LineColor"],
			[4, "Color", 1, "BaseColor"],
			[2, "Metallic", 1, "Metallic"],
			[2, "Roughness", 1, "Roughness"],
			[2, "Alpha", 1, "Alpha"]
		]
	}
}
