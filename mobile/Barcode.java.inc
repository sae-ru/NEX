worker.submit(() -> {
                        try {
                            android.graphics.BitmapFactory.Options opts=new android.graphics.BitmapFactory.Options();
                            opts.inJustDecodeBounds=true;
                            android.graphics.BitmapFactory.decodeFile(f.getPath(),opts);
                            opts.inSampleSize=1;
                            while (Math.max(opts.outWidth,opts.outHeight)/opts.inSampleSize>2048) opts.inSampleSize*=2;
                            opts.inJustDecodeBounds=false;
                            android.graphics.Bitmap bitmap=android.graphics.BitmapFactory.decodeFile(f.getPath(),opts);
                            if (bitmap==null) throw new IOException();
                            int w=bitmap.getWidth(),h=bitmap.getHeight();
                            int[] rgb=new int[w*h];
                            bitmap.getPixels(rgb,0,w,0,0,w,h);
                            bitmap.recycle();
                            com.google.zxing.LuminanceSource source=new com.google.zxing.RGBLuminanceSource(w,h,rgb);
                            com.google.zxing.BinaryBitmap image=new com.google.zxing.BinaryBitmap(
                                new com.google.zxing.common.HybridBinarizer(source));
                            com.google.zxing.Result decoded=new com.google.zxing.MultiFormatReader().decode(image);
                            ok(c,decoded.getText());
                        } catch (com.google.zxing.NotFoundException e) {
                            fail(c,"FORMAT");
                        } catch (Exception e) { error(c,e); }
                        finally { f.delete(); }
                    });
