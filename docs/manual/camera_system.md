# SBgl Camera & Collision System

The camera system in SBgl provides a stateful interface for managing 3D and 2D projections. It is designed to work in conjunction with the math library to produce view and projection matrices suitable for Vulkan rendering.

## Camera Architecture

The `sbgl_Camera` structure encapsulates the necessary data to define a viewing frustum or an orthographic volume.

### Perspective Projection

Perspective cameras simulate a physical lens, where objects further away appear smaller. This is defined by a vertical field of view (FOV), an aspect ratio, and near/far clipping planes.

### Orthographic Projection

Orthographic cameras provide a parallel projection where parallel lines remain parallel and object size is independent of distance from the camera. This is typically used for 2D applications, user interfaces, or technical visualizations.

## View Management

The system utilizes a look-at model for the view matrix. By defining a position, a target point, and an up vector, the system computes the transformation required to orient the world relative to the camera's local coordinate system.

## Far Plane Management

Applications are responsible for managing the far clipping plane to ensure optimal depth buffer precision and visibility in varied environments. Architectural decoupling necessitates that the camera system remains agnostic to world size or chunked data structures.

For large-scale environments, such as voxel-based worlds, a dynamic far plane is recommended. A common heuristic for calculating the far plane distance based on the render radius and chunk size is:

`(radius + 1) * chunk_size * 1.5`

When the far plane or other projection parameters are modified within the `sbgl_Camera` structure, the projection matrix is updated during the subsequent call to `sbgl_CameraGetProjection`.

## Collision Math

The current math header contains scalar vector and matrix operations. It does not expose the batch ray-versus-sphere or ray-versus-AABB intersection API described in earlier versions of this page. Batch collision remains a roadmap item unless implemented in a separate module outside the current public math header.

## Examples

The implementation is accompanied by example applications that demonstrate camera initialization and matrix retrieval.

### Camera Example

The `camera_main.c` application illustrates the configuration of a 3D perspective camera, camera parameters such as field of view and aspect ratio, and retrieval of view and projection matrices.
