// Copyright (c) 2014 Google, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

using System.Buffers.Binary;
using System.Numerics;

namespace LabPlus.Game;

// C# adaptation of farmhashna's >64-byte path. Resource metadata always
// contains at least one 144-byte entry. FarmHash64, not a platform-dependent
// accelerated variant, identifies entries in DOOM Eternal's container.mask.
// Original: google/farmhash 0d859a811870d10f53a594927d0d0b97573ad06d/dev/farmhashna.cc
internal static class ResourceMetadataHash
{
    private const ulong K0 = 0xc3a5c85c97cb3127, K1 = 0xb492b66fbe98f273, K2 = 0x9ae16a3b2f90404f;
    private static ulong Fetch(ReadOnlySpan<byte> bytes, int offset) => BinaryPrimitives.ReadUInt64LittleEndian(bytes[offset..]);
    private static ulong Mix(ulong value) => value ^ (value >> 47);
    private static ulong Hash16(ulong first, ulong second, ulong multiplier)
    {
        unchecked
        {
            ulong a = (first ^ second) * multiplier;
            a ^= a >> 47;
            ulong b = (second ^ a) * multiplier;
            b ^= b >> 47;
            return b * multiplier;
        }
    }
    private static (ulong First, ulong Second) Weak(ReadOnlySpan<byte> bytes, int offset, ulong a, ulong b)
    {
        unchecked
        {
            a += Fetch(bytes, offset);
            b = BitOperations.RotateRight(b + a + Fetch(bytes, offset + 24), 21);
            ulong c = a;
            a += Fetch(bytes, offset + 8) + Fetch(bytes, offset + 16);
            b += BitOperations.RotateRight(a, 44);
            return (a + Fetch(bytes, offset + 24), b + c);
        }
    }
    internal static ulong Compute(ReadOnlySpan<byte> bytes)
    {
        if (bytes.Length <= 64) throw new InvalidDataException("Resource metadata is too short to hash.");
        unchecked
        {
            ulong x = 81;
            ulong y = x * K1 + 113;
            ulong z = Mix(y * K2 + 113) * K2;
            (ulong First, ulong Second) v = (0, 0), w = (0, 0);
            x = x * K2 + Fetch(bytes, 0);
            int offset = 0, end = ((bytes.Length - 1) / 64) * 64;
            do
            {
                x = BitOperations.RotateRight(x + y + v.First + Fetch(bytes, offset + 8), 37) * K1;
                y = BitOperations.RotateRight(y + v.Second + Fetch(bytes, offset + 48), 42) * K1;
                x ^= w.Second;
                y += v.First + Fetch(bytes, offset + 40);
                z = BitOperations.RotateRight(z + w.First, 33) * K1;
                v = Weak(bytes, offset, v.Second * K1, x + w.First);
                w = Weak(bytes, offset + 32, z + w.Second, y + Fetch(bytes, offset + 16));
                (z, x) = (x, z);
                offset += 64;
            } while (offset != end);
            ulong multiplier = K1 + ((z & 0xff) << 1);
            offset = bytes.Length - 64;
            w.First += (ulong)((bytes.Length - 1) & 63);
            v.First += w.First;
            w.First += v.First;
            x = BitOperations.RotateRight(x + y + v.First + Fetch(bytes, offset + 8), 37) * multiplier;
            y = BitOperations.RotateRight(y + v.Second + Fetch(bytes, offset + 48), 42) * multiplier;
            x ^= w.Second * 9;
            y += v.First * 9 + Fetch(bytes, offset + 40);
            z = BitOperations.RotateRight(z + w.First, 33) * multiplier;
            v = Weak(bytes, offset, v.Second * multiplier, x + w.First);
            w = Weak(bytes, offset + 32, z + w.Second, y + Fetch(bytes, offset + 16));
            (z, x) = (x, z);
            return Hash16(Hash16(v.First, w.First, multiplier) + Mix(y) * K0 + z,
                Hash16(v.Second, w.Second, multiplier) + x, multiplier);
        }
    }
}
